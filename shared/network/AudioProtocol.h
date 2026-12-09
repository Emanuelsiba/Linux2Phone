#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace linux2phone {

class AudioProtocol {
public:
    static constexpr std::uint32_t magic = 0x4C325048;
    static constexpr std::size_t headerSize = 28;

    struct PacketHeader {
        std::uint32_t magic;
        std::uint32_t sessionId;
        std::uint32_t sequenceNumber;
        std::uint64_t timestampUs;
        std::uint32_t payloadSize;
        std::uint32_t codec;
    };

    [[nodiscard]] std::vector<std::uint8_t> encode(
        std::uint32_t sessionId,
        std::uint32_t sequenceNumber,
        std::uint64_t timestampUs,
        std::span<const std::uint8_t> payload,
        std::uint32_t codec = 1) const;

    [[nodiscard]] bool decode(
        std::span<const std::uint8_t> packet,
        PacketHeader &header,
        std::span<const std::uint8_t> &payload) const;
};

} // namespace linux2phone
