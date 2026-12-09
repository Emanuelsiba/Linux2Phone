#pragma once

#include <functional>
#include <memory>
#include <vector>

#include <QString>

class PipeWireCapture {
public:
    using FrameCallback =
        std::function<void(const std::vector<float> &frames)>;

    PipeWireCapture();
    ~PipeWireCapture();

    [[nodiscard]] QString start();
    void stop();
    [[nodiscard]] bool running() const;
    void setFrameCallback(FrameCallback callback);
    [[nodiscard]] std::vector<float> latestFrames() const;

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};
