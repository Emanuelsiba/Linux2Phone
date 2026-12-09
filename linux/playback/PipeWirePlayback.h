#pragma once

#include <memory>
#include <span>

#include <QString>

class PipeWirePlayback
{
public:
    PipeWirePlayback();
    ~PipeWirePlayback();

    PipeWirePlayback(const PipeWirePlayback &) = delete;
    PipeWirePlayback &operator=(const PipeWirePlayback &) = delete;

    [[nodiscard]] QString start();
    void stop();
    [[nodiscard]] bool running() const;
    void pushSamples(std::span<const float> interleavedSamples);

private:
    class Impl;
    std::unique_ptr<Impl> m_impl;
};
