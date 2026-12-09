#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <QString>
#include <opus/opus.h>

#include "shared/network/AudioProtocol.h"

class OpusAudioSender {
public:
    enum class Transport {
        Udp,
        Tcp
    };

    OpusAudioSender() = default;
    ~OpusAudioSender();

    OpusAudioSender(const OpusAudioSender &) = delete;
    OpusAudioSender &operator=(const OpusAudioSender &) = delete;

    [[nodiscard]] QString start(
        const QString &host,
        std::uint16_t port,
        Transport transport = Transport::Udp);
    void stop();
    void pushSamples(std::span<const float> interleavedSamples);
    void setVolume(float volume);
    [[nodiscard]] bool running() const;

private:
    static constexpr std::size_t queueLimit = 12;

    int m_socket = -1;
    Transport m_transport = Transport::Udp;
    OpusEncoder *m_encoder = nullptr;
    std::vector<std::uint8_t> m_address;
    std::uint32_t m_sessionId = 0;
    std::uint32_t m_sequenceNumber = 0;
    std::atomic<bool> m_running{false};
    std::atomic<float> m_volume{0.8F};
    std::thread m_worker;
    std::mutex m_mutex;
    std::condition_variable m_condition;
    std::deque<std::vector<float>> m_queue;
    linux2phone::AudioProtocol m_protocol;

    void processQueue();
};
