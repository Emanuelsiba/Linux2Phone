#include "OpusAudioReceiver.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstring>
#include <span>
#include <vector>

#include <opus/opus.h>

#include "shared/common/AudioConfig.h"
#include "shared/network/AudioProtocol.h"

namespace {

constexpr std::size_t maximumOpusPayload = 1275;
constexpr std::size_t maximumPacketSize =
    linux2phone::AudioProtocol::headerSize + maximumOpusPayload;
constexpr std::size_t maximumDecodedFrames = 5760;

bool receiveExact(int socket, std::uint8_t *buffer, std::size_t size)
{
    std::size_t receivedTotal = 0;
    while (receivedTotal < size) {
        const ssize_t received =
            ::recv(socket, buffer + receivedTotal, size - receivedTotal, 0);
        if (received < 0 && errno == EINTR) {
            continue;
        }
        if (received <= 0) {
            return false;
        }
        receivedTotal += static_cast<std::size_t>(received);
    }
    return true;
}

std::uint32_t readUint32(const std::uint8_t *bytes)
{
    return static_cast<std::uint32_t>(bytes[0])
        | (static_cast<std::uint32_t>(bytes[1]) << 8)
        | (static_cast<std::uint32_t>(bytes[2]) << 16)
        | (static_cast<std::uint32_t>(bytes[3]) << 24);
}

class DecoderSession
{
public:
    explicit DecoderSession(PipeWirePlayback &playback)
        : m_playback(playback)
    {
    }

    ~DecoderSession()
    {
        if (m_decoder) {
            opus_decoder_destroy(m_decoder);
        }
    }

    bool decode(std::span<const std::uint8_t> bytes, QString &errorMessage)
    {
        linux2phone::AudioProtocol protocol;
        linux2phone::AudioProtocol::PacketHeader header{};
        std::span<const std::uint8_t> payload;
        if (!protocol.decode(bytes, header, payload)
            || header.codec != 1
            || payload.empty()
            || payload.size() > maximumOpusPayload) {
            errorMessage = QStringLiteral("cabeçalho ou payload inválido");
            return false;
        }

        if (!m_hasSession || m_sessionId != header.sessionId) {
            if (m_decoder) {
                opus_decoder_destroy(m_decoder);
            }
            int error = OPUS_OK;
            m_decoder = opus_decoder_create(
                linux2phone::AudioConfig::sampleRate,
                linux2phone::AudioConfig::channels,
                &error);
            if (!m_decoder || error != OPUS_OK) {
                m_decoder = nullptr;
                errorMessage = QStringLiteral(
                    "não foi possível criar o descodificador Opus");
                return false;
            }
            m_sessionId = header.sessionId;
            m_lastSequence = header.sequenceNumber;
            m_hasSession = true;
        } else {
            const auto sequenceDelta = static_cast<std::int32_t>(
                header.sequenceNumber - m_lastSequence);
            if (sequenceDelta <= 0) {
                return true;
            }
            m_lastSequence = header.sequenceNumber;
        }

        std::array<float, maximumDecodedFrames
                * linux2phone::AudioConfig::channels> decoded{};
        const int frameCount = opus_decode_float(
            m_decoder,
            payload.data(),
            static_cast<opus_int32>(payload.size()),
            decoded.data(),
            static_cast<int>(maximumDecodedFrames),
            0);
        if (frameCount <= 0) {
            errorMessage = QStringLiteral("descodificação Opus falhou: %1")
                .arg(QString::fromLatin1(opus_strerror(frameCount)));
            return false;
        }
        m_playback.pushSamples(std::span<const float>(
            decoded.data(),
            static_cast<std::size_t>(frameCount)
                * linux2phone::AudioConfig::channels));
        return true;
    }

private:
    PipeWirePlayback &m_playback;
    OpusDecoder *m_decoder = nullptr;
    std::uint32_t m_sessionId = 0;
    std::uint32_t m_lastSequence = 0;
    bool m_hasSession = false;
};

} // namespace

OpusAudioReceiver::OpusAudioReceiver(StatusCallback statusCallback)
    : m_statusCallback(std::move(statusCallback))
{
}

OpusAudioReceiver::~OpusAudioReceiver()
{
    stop();
}

QString OpusAudioReceiver::start()
{
    if (m_running.load()) {
        return {};
    }

    const QString playbackError = m_playback.start();
    if (!playbackError.isEmpty()) {
        return playbackError;
    }

    const int udpSocket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (udpSocket < 0) {
        m_playback.stop();
        return QStringLiteral("Não foi possível abrir o receptor UDP: %1")
            .arg(QString::fromLocal8Bit(std::strerror(errno)));
    }

    int reuseAddress = 1;
    ::setsockopt(
        udpSocket, SOL_SOCKET, SO_REUSEADDR,
        &reuseAddress, sizeof(reuseAddress));
    sockaddr_in localAddress{};
    localAddress.sin_family = AF_INET;
    localAddress.sin_addr.s_addr = htonl(INADDR_ANY);
    localAddress.sin_port = htons(port);
    if (::bind(udpSocket, reinterpret_cast<sockaddr *>(&localAddress),
               sizeof(localAddress)) < 0) {
        const QString error = QStringLiteral("Não foi possível escutar UDP na "
            "porta %1: %2")
            .arg(port)
            .arg(QString::fromLocal8Bit(std::strerror(errno)));
        ::close(udpSocket);
        m_playback.stop();
        return error;
    }

    const int tcpServer = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (tcpServer < 0) {
        const QString error = QStringLiteral("Não foi possível abrir o "
            "receptor TCP: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
        ::close(udpSocket);
        m_playback.stop();
        return error;
    }
    ::setsockopt(
        tcpServer, SOL_SOCKET, SO_REUSEADDR,
        &reuseAddress, sizeof(reuseAddress));
    if (::bind(tcpServer, reinterpret_cast<sockaddr *>(&localAddress),
               sizeof(localAddress)) < 0
        || ::listen(tcpServer, 1) < 0) {
        const QString error = QStringLiteral("Não foi possível escutar TCP na "
            "porta %1: %2")
            .arg(port)
            .arg(QString::fromLocal8Bit(std::strerror(errno)));
        ::close(tcpServer);
        ::close(udpSocket);
        m_playback.stop();
        return error;
    }

    m_udpSocket = udpSocket;
    m_tcpServer = tcpServer;
    m_running = true;
    m_udpWorker = std::thread([this]() { udpReceiveLoop(); });
    m_tcpWorker = std::thread([this]() { tcpAcceptLoop(); });
    reportStatus(QStringLiteral("Player ativo na porta UDP/TCP %1.").arg(port));
    return {};
}

void OpusAudioReceiver::stop()
{
    if (!m_running.exchange(false)) {
        if (m_udpWorker.joinable()) {
            m_udpWorker.join();
        }
        if (m_tcpWorker.joinable()) {
            m_tcpWorker.join();
        }
        return;
    }

    const int udpSocket = m_udpSocket.exchange(-1);
    if (udpSocket >= 0) {
        ::shutdown(udpSocket, SHUT_RDWR);
        ::close(udpSocket);
    }
    const int tcpClient = m_tcpClient.exchange(-1);
    if (tcpClient >= 0) {
        ::shutdown(tcpClient, SHUT_RDWR);
        ::close(tcpClient);
    }
    const int tcpServer = m_tcpServer.exchange(-1);
    if (tcpServer >= 0) {
        ::shutdown(tcpServer, SHUT_RDWR);
        ::close(tcpServer);
    }
    if (m_udpWorker.joinable()) {
        m_udpWorker.join();
    }
    if (m_tcpWorker.joinable()) {
        m_tcpWorker.join();
    }
    m_playback.stop();
}

bool OpusAudioReceiver::running() const
{
    return m_running.load();
}

void OpusAudioReceiver::udpReceiveLoop()
{
    DecoderSession decoder(m_playback);
    std::array<std::uint8_t, maximumPacketSize> bytes{};
    bool reportedPlayback = false;
    while (m_running.load()) {
        const int socket = m_udpSocket.load();
        if (socket < 0) {
            break;
        }
        const ssize_t received =
            ::recvfrom(socket, bytes.data(), bytes.size(), 0, nullptr, nullptr);
        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (m_running.load()) {
                reportStatus(QStringLiteral("Erro ao receber áudio UDP: %1")
                    .arg(QString::fromLocal8Bit(std::strerror(errno))));
            }
            break;
        }
        if (!m_running.load()) {
            break;
        }
        QString errorMessage;
        if (!decoder.decode(std::span<const std::uint8_t>(
                bytes.data(), static_cast<std::size_t>(received)),
                errorMessage)) {
            reportStatus(QStringLiteral("Pacote de áudio UDP inválido: %1.")
                .arg(errorMessage));
        } else if (!reportedPlayback) {
            reportedPlayback = true;
            reportStatus(QStringLiteral("Recebendo áudio por Wi-Fi."));
        }
    }
}

void OpusAudioReceiver::tcpAcceptLoop()
{
    while (m_running.load()) {
        const int server = m_tcpServer.load();
        if (server < 0) {
            break;
        }
        const int client = ::accept(server, nullptr, nullptr);
        if (client < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (m_running.load()) {
                reportStatus(QStringLiteral("Erro ao aceitar ligação TCP: %1")
                    .arg(QString::fromLocal8Bit(std::strerror(errno))));
            }
            break;
        }

        m_tcpClient = client;
        reportStatus(QStringLiteral("Recebendo áudio pela ligação TCP."));
        receiveTcpClient(client);
        const int activeClient = m_tcpClient.exchange(-1);
        if (activeClient >= 0) {
            ::close(activeClient);
        }
        if (m_running.load()) {
            reportStatus(QStringLiteral("À espera de uma ligação TCP."));
        }
    }
}

void OpusAudioReceiver::receiveTcpClient(int client)
{
    DecoderSession decoder(m_playback);
    std::array<std::uint8_t, linux2phone::AudioProtocol::headerSize> header{};
    while (m_running.load()) {
        if (!receiveExact(client, header.data(), header.size())) {
            return;
        }
        const std::uint32_t payloadSize = readUint32(header.data() + 20);
        if (payloadSize == 0 || payloadSize > maximumOpusPayload) {
            reportStatus(QStringLiteral("Cabeçalho de áudio TCP inválido."));
            return;
        }
        std::vector<std::uint8_t> packet(header.size() + payloadSize);
        std::copy(header.begin(), header.end(), packet.begin());
        if (!receiveExact(
                client, packet.data() + header.size(), payloadSize)) {
            return;
        }
        QString errorMessage;
        if (!decoder.decode(packet, errorMessage)) {
            reportStatus(QStringLiteral("Pacote de áudio TCP inválido: %1.")
                .arg(errorMessage));
        }
    }
}

void OpusAudioReceiver::reportStatus(const QString &status) const
{
    if (m_statusCallback) {
        m_statusCallback(status);
    }
}
