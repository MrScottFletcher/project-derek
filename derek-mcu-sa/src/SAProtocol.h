#pragma once

#include <Arduino.h>

// This file is intentionally duplicated in each deployable Arduino target so
// either sketch can be opened and compiled independently by Arduino IDE.
namespace derek_sa {
constexpr uint16_t kProtocolMagic = 0x5341;  // "SA"
constexpr uint8_t kProtocolVersion = 1;
constexpr uint8_t kBroadcastClusterId = 0xFF;
// Every SA node pins its radio to this 2.4 GHz channel.  ESP-NOW only works
// between nodes on the same channel, and the C5 MCU is dual-band, so neither
// side may be left on the driver default.  Change both copies together.
constexpr uint8_t kEspNowChannel = 1;
// kPacketTest carries a TestAction in CommandPacket::sequenceId.  The packet
// shape is unchanged, so the version stays 1; clusters built before test mode
// existed ignore the unknown kind.
enum PacketKind : uint8_t { kPacketDiscover = 1, kPacketPlaySequence = 2, kPacketRest = 3, kPacketStatus = 4, kPacketTest = 5 };
enum TestAction : uint8_t {
  kTestNone = 0, kTestUp = 1, kTestDown = 2, kTestLeft = 3, kTestRight = 4,
  kTestRed = 5, kTestGreen = 6, kTestBlue = 7, kTestWhite = 8, kTestOff = 9, kTestActionCount,
};
// Test-packet flag OR'd into the TestAction byte.  Set on Up/Down when the
// MCU's Speedramp box is unchecked: the lift moves at once instead of slewing.
// Clusters built before this flag reject the flagged action (>= count).
constexpr uint8_t kTestFlagNoRamp = 0x80;
constexpr uint8_t kTestActionMask = 0x7F;
enum SequenceId : uint8_t {
  kSequenceRest = 0, kSequenceMerryChristmas = 1, kSequenceGoingShopping = 2,
  kSequenceThankYouDonation = 3, kSequenceSantasHelper = 4, kSequenceCount,
};
#pragma pack(push, 1)
struct CommandPacket { uint16_t magic; uint8_t version; uint8_t kind; uint8_t clusterId; uint8_t sequenceId; uint16_t commandId; };
struct StatusPacket { uint16_t magic; uint8_t version; uint8_t kind; uint8_t clusterId; uint8_t runningSequenceId; uint16_t commandId; uint8_t pirBits; uint16_t healthFlags; uint32_t uptimeMs; };
#pragma pack(pop)
static_assert(sizeof(CommandPacket) == 8, "Unexpected SA command packet padding");
inline bool isValidHeader(const uint8_t* data, size_t length) {
  return data != nullptr && length >= 4 &&
      static_cast<uint16_t>(data[0] | (static_cast<uint16_t>(data[1]) << 8)) == kProtocolMagic && data[2] == kProtocolVersion;
}
}  // namespace derek_sa
