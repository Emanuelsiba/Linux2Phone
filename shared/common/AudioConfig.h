#pragma once

#include <cstddef>
#include <cstdint>

namespace linux2phone {

struct AudioConfig {
    static constexpr std::uint32_t sampleRate = 48000;
    static constexpr std::uint16_t channels = 2;
    static constexpr std::uint32_t frameDurationMs = 20;
    static constexpr std::size_t frameSize =
        sampleRate * frameDurationMs / 1000;
};

} // namespace linux2phone
