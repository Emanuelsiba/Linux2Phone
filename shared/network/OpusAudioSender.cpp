#include "OpusAudioSender.h"

#include <opus/opus.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <chrono>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <random>
#include <string>

#include "shared/common/AudioConfig.h"

namespace {

constexpr std::uint32_t opusCodecId = 1;
constexpr std::size_t opusMaximumPacketSize = 4000;
constexpr std::size_t maximumUdpPayload = 65507;

std::uint64_t monotonicTimestampUs()
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
}

bool sendAll(int socketFd, const std::uint8_t *data, std::size_t size)
{
    std::size_t sentTotal = 0;
    while (sentTotal < size) {
        const ssize_t sent = ::send(
            socketFd, data + sentTotal, size - sentTotal, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR) {
            continue;
        }
        if (sent <= 0) {
            return false;
        }
        sentTotal += static_cast<std::size_t>(sent);
    }
    return true;
}

} // namespace

OpusAudioSender::~OpusAudioSender()
{
    stop();
}

QString OpusAudioSender::start(
    const QString &host,
    std::uint16_t port,
    Transport transport)
{
    if (m_running.load()) {
        return {};
    }
    if (m_worker.joinable()) {
        stop();
    }

    const std::string hostname = host.trimmed().toStdString();
    if (hostname.empty() || port == 0) {
        return QStringLiteral("Informe um endereço IP e uma porta válidos.");
    }

    const std::string service = std::to_string(port);
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = transport == Transport::Udp ? SOCK_DGRAM : SOCK_STREAM;
    hints.ai_protocol = transport == Transport::Udp ? IPPROTO_UDP : IPPROTO_TCP;

    addrinfo *addresses = nullptr;
    const int lookupResult =
        getaddrinfo(hostname.c_str(), service.c_str(), &hints, &addresses);
    if (lookupResult != 0) {
        return QStringLiteral("Endereço do dispositivo inválido: %1")
            .arg(QString::fromLocal8Bit(gai_strerror(lookupResult)));
    }

    int socketFd = -1;
    int lastSocketError = 0;
    std::vector<std::uint8_t> address;
    for (addrinfo *candidate = addresses; candidate; candidate = candidate->ai_next) {
        const int candidateSocket = ::socket(
            candidate->ai_family, candidate->ai_socktype, candidate->ai_protocol);
        if (candidateSocket < 0) {
            lastSocketError = errno;
            continue;
        }

        if (transport == Transport::Tcp
            && ::connect(candidateSocket, candidate->ai_addr,
                         candidate->ai_addrlen) < 0) {
            lastSocketError = errno;
            ::close(candidateSocket);
            continue;
        }

        socketFd = candidateSocket;
        address.resize(candidate->ai_addrlen);
        std::memcpy(address.data(), candidate->ai_addr, candidate->ai_addrlen);
        break;
    }
    freeaddrinfo(addresses);

    if (socketFd < 0) {
        const QString transportName =
            transport == Transport::Udp ? QStringLiteral("UDP") : QStringLiteral("TCP");
        return QStringLiteral("Não foi possível criar/conectar o socket %1: %2")
            .arg(transportName, QString::fromLocal8Bit(std::strerror(lastSocketError)));
    }

    if (transport == Transport::Tcp) {
        const int noDelay = 1;
        if (::setsockopt(socketFd, IPPROTO_TCP, TCP_NODELAY,
                         &noDelay, sizeof(noDelay)) < 0) {
            const QString error = QStringLiteral(
                "Não foi possível reduzir a latência do socket TCP: %1")
                .arg(QString::fromLocal8Bit(std::strerror(errno)));
            ::close(socketFd);
            return error;
        }
        const timeval sendTimeout{1, 0};
        if (::setsockopt(socketFd, SOL_SOCKET, SO_SNDTIMEO,
                         &sendTimeout, sizeof(sendTimeout)) < 0) {
            const QString error = QStringLiteral(
                "Não foi possível configurar o socket TCP: %1")
                .arg(QString::fromLocal8Bit(std::strerror(errno)));
            ::close(socketFd);
            return error;
        }
    }

    int opusError = OPUS_OK;
    OpusEncoder *encoder = opus_encoder_create(
        linux2phone::AudioConfig::sampleRate,
        linux2phone::AudioConfig::channels,
        OPUS_APPLICATION_AUDIO,
        &opusError);
    if (!encoder || opusError != OPUS_OK) {
        if (encoder) {
            opus_encoder_destroy(encoder);
        }
        ::close(socketFd);
        return QStringLiteral("Não foi possível inicializar o codificador Opus.");
    }

    opusError = opus_encoder_ctl(encoder, OPUS_SET_BITRATE(128000));
    if (opusError == OPUS_OK) {
        opusError = opus_encoder_ctl(encoder, OPUS_SET_COMPLEXITY(5));
    }
    if (opusError != OPUS_OK) {
        opus_encoder_destroy(encoder);
        ::close(socketFd);
        return QStringLiteral("Não foi possível configurar o codificador Opus.");
    }

    m_socket = socketFd;
    m_transport = transport;
    m_encoder = encoder;
    m_address = std::move(address);
    std::random_device random;
    m_sessionId = (static_cast<std::uint32_t>(random()) << 16)
        ^ static_cast<std::uint32_t>(random());
    m_sequenceNumber = 0;

    m_running = true;
    m_worker = std::thread([this]() { processQueue(); });
    return {};
}

void OpusAudioSender::stop()
{
    m_running = false;
    if (m_socket >= 0 && m_transport == Transport::Tcp) {
        ::shutdown(m_socket, SHUT_RDWR);
    }
    m_condition.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }

    if (m_socket >= 0) {
        ::close(m_socket);
        m_socket = -1;
    }
    if (m_encoder) {
        opus_encoder_destroy(m_encoder);
        m_encoder = nullptr;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
}

void OpusAudioSender::pushSamples(std::span<const float> interleavedSamples)
{
    if (!m_running.load() || interleavedSamples.empty()) {
        return;
    }

    std::vector<float> samples(interleavedSamples.begin(), interleavedSamples.end());
    const float volume = m_volume.load();
    for (float &sample : samples) {
        sample *= volume;
    }
    if (samples.size() % linux2phone::AudioConfig::channels != 0) {
        samples.pop_back();
    }
    if (samples.empty()) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_queue.size() == queueLimit) {
            m_queue.pop_front();
        }
        m_queue.push_back(std::move(samples));
    }
    m_condition.notify_one();
}

void OpusAudioSender::setVolume(float volume)
{
    m_volume = std::clamp(volume, 0.0F, 1.0F);
}

bool OpusAudioSender::running() const
{
    return m_running.load();
}

void OpusAudioSender::processQueue()
{
    constexpr std::size_t samplesPerFrame =
        linux2phone::AudioConfig::frameSize * linux2phone::AudioConfig::channels;
    std::vector<float> pending;
    pending.reserve(samplesPerFrame * 4);
    std::vector<std::uint8_t> encoded(opusMaximumPacketSize);

    while (true) {
        std::vector<float> samples;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_condition.wait(lock, [this]() {
                return !m_running.load() || !m_queue.empty();
            });
            if (!m_queue.empty()) {
                samples = std::move(m_queue.front());
                m_queue.pop_front();
            } else if (!m_running.load()) {
                break;
            }
        }

        if (samples.empty()) {
            continue;
        }
        pending.insert(pending.end(), samples.begin(), samples.end());

        while (pending.size() >= samplesPerFrame) {
            const int encodedSize = opus_encode_float(
                m_encoder,
                pending.data(),
                static_cast<int>(linux2phone::AudioConfig::frameSize),
                encoded.data(),
                static_cast<opus_int32>(encoded.size()));
            pending.erase(pending.begin(), pending.begin() + samplesPerFrame);
            if (encodedSize < 0
                || static_cast<std::size_t>(encodedSize)
                    + linux2phone::AudioProtocol::headerSize > maximumUdpPayload) {
                continue;
            }

            const auto packet = m_protocol.encode(
                m_sessionId,
                m_sequenceNumber++,
                monotonicTimestampUs(),
                std::span<const std::uint8_t>(
                    encoded.data(), static_cast<std::size_t>(encodedSize)),
                opusCodecId);

            bool sent = false;
            if (m_transport == Transport::Udp) {
                const auto *destination =
                    reinterpret_cast<const sockaddr *>(m_address.data());
                const auto sentSize = sendto(
                    m_socket,
                    packet.data(),
                    packet.size(),
                    0,
                    destination,
                    static_cast<socklen_t>(m_address.size()));
                sent = sentSize >= 0
                    && static_cast<std::size_t>(sentSize) == packet.size();
            } else {
                sent = sendAll(m_socket, packet.data(), packet.size());
            }
            if (!sent) {
                m_running = false;
                std::lock_guard<std::mutex> lock(m_mutex);
                m_queue.clear();
                break;
            }
        }
    }

}
