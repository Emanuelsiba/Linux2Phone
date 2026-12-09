#pragma once

#include <atomic>
#include <functional>
#include <thread>

#include <QString>

#include "linux/playback/PipeWirePlayback.h"

class OpusAudioReceiver
{
public:
    using StatusCallback = std::function<void(const QString &status)>;

    explicit OpusAudioReceiver(StatusCallback statusCallback = {});
    ~OpusAudioReceiver();

    OpusAudioReceiver(const OpusAudioReceiver &) = delete;
    OpusAudioReceiver &operator=(const OpusAudioReceiver &) = delete;

    [[nodiscard]] QString start();
    void stop();
    [[nodiscard]] bool running() const;

private:
    static constexpr std::uint16_t port = 50005;

    StatusCallback m_statusCallback;
    PipeWirePlayback m_playback;
    std::atomic<bool> m_running{false};
    std::atomic<int> m_udpSocket{-1};
    std::atomic<int> m_tcpServer{-1};
    std::atomic<int> m_tcpClient{-1};
    std::thread m_udpWorker;
    std::thread m_tcpWorker;

    void udpReceiveLoop();
    void tcpAcceptLoop();
    void receiveTcpClient(int client);
    void reportStatus(const QString &status) const;
};
