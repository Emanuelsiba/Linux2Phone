#include "AudioProtocol.h"

#include <cstring>

namespace linux2phone {

namespace {

void writeUint32(std::uint8_t *destination, std::uint32_t value)
{
    destination[0] = static_cast<std::uint8_t>(value);
    destination[1] = static_cast<std::uint8_t>(value >> 8);
    destination[2] = static_cast<std::uint8_t>(value >> 16);
    destination[3] = static_cast<std::uint8_t>(value >> 24);
}

void writeUint64(std::uint8_t *destination, std::uint64_t value)
{
    for (std::size_t i = 0; i < 8; ++i) {
        destination[i] = static_cast<std::uint8_t>(value >> (i * 8));
    }
}

std::uint32_t readUint32(const std::uint8_t *source)
{
    return static_cast<std::uint32_t>(source[0])
        | (static_cast<std::uint32_t>(source[1]) << 8)
        | (static_cast<std::uint32_t>(source[2]) << 16)
        | (static_cast<std::uint32_t>(source[3]) << 24);
}

std::uint64_t readUint64(const std::uint8_t *source)
{
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        value |= static_cast<std::uint64_t>(source[i]) << (i * 8);
    }
    return value;
}

} // namespace

std::vector<std::uint8_t> AudioProtocol::encode(
    std::uint32_t sessionId,
    std::uint32_t sequenceNumber,
    std::uint64_t timestampUs,
    std::span<const std::uint8_t> payload,
    std::uint32_t codec) const
{
    std::vector<std::uint8_t> packet(headerSize + payload.size());
    writeUint32(packet.data(), magic);
    writeUint32(packet.data() + 4, sessionId);
    writeUint32(packet.data() + 8, sequenceNumber);
    writeUint64(packet.data() + 12, timestampUs);
    writeUint32(packet.data() + 20, static_cast<std::uint32_t>(payload.size()));
    writeUint32(packet.data() + 24, codec);

    if (!payload.empty()) {
        std::memcpy(packet.data() + headerSize, payload.data(), payload.size());
    }
    return packet;
}

bool AudioProtocol::decode(
    std::span<const std::uint8_t> packet,
    PacketHeader &header,
    std::span<const std::uint8_t> &payload) const
{
    if (packet.size() < headerSize) {
        return false;
    }

    header.magic = readUint32(packet.data());
    header.sessionId = readUint32(packet.data() + 4);
    header.sequenceNumber = readUint32(packet.data() + 8);
    header.timestampUs = readUint64(packet.data() + 12);
    header.payloadSize = readUint32(packet.data() + 20);
    header.codec = readUint32(packet.data() + 24);

    if (header.magic != magic
        || header.payloadSize != packet.size() - headerSize) {
        return false;
    }

    payload = packet.subspan(headerSize);
    return true;
}

} // namespace linux2phone
