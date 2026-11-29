// void setup() {
//   Serial.begin(115200);
//   Serial.println("ESP32-C5 started");
// }

// void loop() {
//   delay(1000);
//   Serial.println("Still running");
// }

//=================

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <soc/soc_caps.h>

#include "src/SAProtocol.h"
#include "src/WaveshareTouchUi.h"
#include "src/Board_IO.h"

#ifndef ARDUINO_ARCH_ESP32
#error "This sketch targets ESP32-class boards."
#endif

// Standalone MCU firmware: no QLC+, OSC, Art-Net, router, or PC is required.
namespace {
using namespace derek_sa;

// Shown at the top right of the display.  Increment on every upload.
constexpr const char* kFirmwareVersion = "v2";

constexpr bool kEnableSerialLogs = true;
constexpr uint8_t kMaxClusters = 15;
constexpr uint32_t kDiscoveryIntervalMs = 2000;
constexpr uint32_t kStatusPageIntervalMs = 1000;
constexpr uint32_t kClusterOfflineMs = 5000;
constexpr uint32_t kRemoteDebounceMs = 125;
constexpr uint8_t kBootButtonPin = 28;
constexpr uint32_t kBoardButtonDebounceMs = 50;
constexpr uint32_t kBoardButtonPollMs = 20;  // PWR is read over the I2C bus shared with touch
constexpr uint8_t kBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

// RX480E receiver outputs for fob A, B, C, D; -1 means not connected.  The
// Halloween MCU used GPIO 18/17/16/15, but on the ESP32-C5 GPIO15-22 are the
// flash/PSRAM bus, so touching them crashes the board.  Assign free GPIOs from
// the C5 board's 32-pin header (check the Waveshare schematic) once wired.
constexpr int8_t kRemoteButtonPins[4] = {-1, -1, -1, -1};

// GPIOs this board already uses: LCD SPI 2/5/6/7/8, USB 13/14, flash/PSRAM
// 15-22, board I2C 26/27, BOOT 28.
constexpr bool isUsableRemotePin(int8_t pin) {
  return pin < 0 || (pin < 29 && pin != 2 && !(pin >= 5 && pin <= 8) && pin != 13 && pin != 14 &&
                     !(pin >= 15 && pin <= 22) && pin != 26 && pin != 27 && pin != 28);
}
static_assert(isUsableRemotePin(kRemoteButtonPins[0]) && isUsableRemotePin(kRemoteButtonPins[1]) &&
                  isUsableRemotePin(kRemoteButtonPins[2]) && isUsableRemotePin(kRemoteButtonPins[3]),
              "An RF receiver pin is reserved by the ESP32-C5 board");
constexpr SequenceId kRemoteSequences[4] = {
    kSequenceMerryChristmas, kSequenceGoingShopping,
    kSequenceThankYouDonation, kSequenceSantasHelper};

struct ClusterRuntime {
  bool known;
  uint8_t mac[6];
  uint8_t clusterId;
  uint8_t runningSequence;
  uint8_t pirBits;
  uint16_t healthFlags;
  uint32_t lastSeenAtMs;
};

ClusterRuntime gClusters[kMaxClusters] = {};
bool gRemoteWasPressed[4] = {};
uint32_t gRemoteLastAtMs[4] = {};
uint16_t gCommandId = 1;
uint32_t gLastDiscoveryAtMs = 0;
uint32_t gLastUiAtMs = 0;
SequenceId gSelectedSequence = kSequenceRest;
bool gTestPoseActive = false;  // a test command was the last thing sent
bool gRadioReady = false;
portMUX_TYPE gClusterMux = portMUX_INITIALIZER_UNLOCKED;

bool ensurePeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = kEspNowChannel;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

const char* sequenceName(SequenceId id) {
  switch (id) {
    case kSequenceMerryChristmas: return "Merry Christmas!";
    case kSequenceGoingShopping: return "Going Shopping";
    case kSequenceThankYouDonation: return "Thank you for your donation!";
    case kSequenceSantasHelper: return "Look, it's a Santa's Helper!";
    default: return "At rest";
  }
}

int8_t findCluster(uint8_t clusterId) {
  for (uint8_t i = 0; i < kMaxClusters; ++i) if (gClusters[i].known && gClusters[i].clusterId == clusterId) return i;
  return -1;
}
int8_t reserveCluster(const uint8_t* mac, uint8_t clusterId) {
  int8_t slot = findCluster(clusterId);
  if (slot >= 0) return slot;
  for (uint8_t i = 0; i < kMaxClusters; ++i) if (!gClusters[i].known) { gClusters[i].known = true; gClusters[i].clusterId = clusterId; memcpy(gClusters[i].mac, mac, 6); return i; }
  return -1;
}
// argument is a SequenceId, or a TestAction for kPacketTest.
void sendCommand(PacketKind kind, uint8_t argument, uint8_t clusterId = kBroadcastClusterId) {
  CommandPacket command = {kProtocolMagic, kProtocolVersion, kind, clusterId, argument, gCommandId++};
  esp_now_send(kBroadcastMac, reinterpret_cast<const uint8_t*>(&command), sizeof(command));
}
void requestSequence(SequenceId sequence) {
  gSelectedSequence = sequence; gTestPoseActive = false;
  sendCommand(sequence == kSequenceRest ? kPacketRest : kPacketPlaySequence, sequence);
  if (kEnableSerialLogs) Serial.printf("Starting: %s\n", sequenceName(sequence));
}
// argument is a TestAction, possibly with kTestFlagNoRamp set.
void requestTest(uint8_t argument) {
  const uint8_t action = argument & kTestActionMask;
  if (action == kTestNone || action >= kTestActionCount) return;
  gTestPoseActive = true;
  sendCommand(kPacketTest, argument);
  if (kEnableSerialLogs) Serial.printf("Test action %u%s sent to all clusters\n", action, (argument & kTestFlagNoRamp) ? " (no ramp)" : "");
}
void sendDiscovery() { sendCommand(kPacketDiscover, kSequenceRest); }

void updateRemote(uint32_t nowMs) {
  for (uint8_t i = 0; i < 4; ++i) {
    if (kRemoteButtonPins[i] < 0) continue;
    const bool pressed = digitalRead(kRemoteButtonPins[i]) == HIGH;
    if (pressed && !gRemoteWasPressed[i] && nowMs - gRemoteLastAtMs[i] >= kRemoteDebounceMs) { requestSequence(kRemoteSequences[i]); gRemoteLastAtMs[i] = nowMs; }
    gRemoteWasPressed[i] = pressed;
  }
}
// Hooks for the two software-readable buttons. RESET is a hardware reset and
// cannot generate an in-process click event; its cause is reported on boot.
void onBootButtonPressed() { Serial.println("Board BOOT pressed"); }
void onPowerButtonPressed() { Serial.println("Board PWR pressed"); }
void updateBoardButtons(uint32_t nowMs) {
  static bool bootPrevious = false, powerPrevious = false;
  static uint32_t bootChanged = 0, powerChanged = 0;
  static bool bootReported = false, powerReported = false;
  static uint32_t lastPollAtMs = 0;
  if (nowMs - lastPollAtMs < kBoardButtonPollMs) return;
  lastPollAtMs = nowMs;
  const bool boot = digitalRead(kBootButtonPin) == LOW;
  bool power = powerPrevious;
  Board_ReadPowerButton(power);
  if (boot != bootPrevious) { bootPrevious = boot; bootChanged = nowMs; }
  if (power != powerPrevious) { powerPrevious = power; powerChanged = nowMs; }
  if (nowMs - bootChanged >= kBoardButtonDebounceMs && boot != bootReported) { bootReported = boot; if (boot) onBootButtonPressed(); }
  if (nowMs - powerChanged >= kBoardButtonDebounceMs && power != powerReported) { powerReported = power; if (power) onPowerButtonPressed(); }
}
void updateSerial() {
  while (Serial.available()) {
    const char key = static_cast<char>(Serial.read());
    if (key >= '1' && key <= '4') requestSequence(static_cast<SequenceId>(key - '0'));
    if (key == '0' || key == 'r' || key == 'R') requestSequence(kSequenceRest);
  }
}
void showStatus(uint32_t nowMs) {
  uint8_t online = 0;
  portENTER_CRITICAL(&gClusterMux);
  for (const ClusterRuntime& cluster : gClusters) if (cluster.known && nowMs - cluster.lastSeenAtMs < kClusterOfflineMs) ++online;
  portEXIT_CRITICAL(&gClusterMux);
  const char* name = gTestPoseActive ? "Test pose" : sequenceName(gSelectedSequence);
  if (kEnableSerialLogs) Serial.printf("SA: %s | clusters %u\n", name, online);
  touchUiStatus(name, online, gRadioReady);
}

#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onReceive(const esp_now_recv_info_t* info, const uint8_t* data, int len) { const uint8_t* mac = info ? info->src_addr : nullptr;
#else
void onReceive(const uint8_t* mac, const uint8_t* data, int len) {
#endif
  if (!mac || !isValidHeader(data, len) || len != sizeof(StatusPacket)) return;
  StatusPacket status = {}; memcpy(&status, data, sizeof(status));
  if (status.kind != kPacketStatus || status.clusterId >= kMaxClusters) return;
  const uint32_t receivedAt = millis();
  portENTER_CRITICAL(&gClusterMux);
  const int8_t slot = reserveCluster(mac, status.clusterId);
  if (slot >= 0) { ClusterRuntime& cluster = gClusters[slot]; cluster.runningSequence = status.runningSequenceId; cluster.pirBits = status.pirBits; cluster.healthFlags = status.healthFlags; cluster.lastSeenAtMs = receivedAt; }
  portEXIT_CRITICAL(&gClusterMux);
}

bool startRadio() {
  Serial.printf("Free heap before radio: internal %u, PSRAM %u\n",
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
  if (!WiFi.mode(WIFI_STA)) { Serial.println("Radio: WiFi.mode(STA) failed"); return false; }
  WiFi.disconnect(false, true);
#if SOC_WIFI_SUPPORT_5G
  if (!WiFi.setBandMode(WIFI_BAND_MODE_2G_ONLY)) Serial.println("Radio: 2.4 GHz band mode not set");  // S3 clusters are 2.4 GHz only
#endif
  esp_err_t err = esp_wifi_set_channel(kEspNowChannel, WIFI_SECOND_CHAN_NONE);
  if (err != ESP_OK) { Serial.printf("Radio: set channel failed: %s\n", esp_err_to_name(err)); return false; }
  err = esp_now_init();
  if (err != ESP_OK) { Serial.printf("Radio: esp_now_init failed: %s\n", esp_err_to_name(err)); return false; }
  if (!ensurePeer(kBroadcastMac)) { Serial.println("Radio: broadcast peer not added"); return false; }
  esp_now_register_recv_cb(onReceive);
  return true;
}

}  // namespace

void setup() {
  if (kEnableSerialLogs) Serial.begin(115200);
  // Drop serial output instead of waiting when no terminal is reading the USB port.
  Serial.setTxTimeoutMs(0);
  Serial.printf("Derek SA MCU firmware %s\n", kFirmwareVersion);
  // Pull-downs keep an unconnected or unpowered receiver from triggering shows.
  for (uint8_t i = 0; i < 4; ++i) {
    if (kRemoteButtonPins[i] < 0) continue;
    pinMode(kRemoteButtonPins[i], INPUT_PULLDOWN);
    gRemoteWasPressed[i] = digitalRead(kRemoteButtonPins[i]) == HIGH; gRemoteLastAtMs[i] = millis() - kRemoteDebounceMs;
  }
  pinMode(kBootButtonPin, INPUT_PULLUP);
  Serial.printf("Reset reason: %d (RESET is a hardware reset)\n", static_cast<int>(esp_reset_reason()));
  if (!touchUiBegin(kFirmwareVersion)) Serial.println("Display or touch unavailable; RF and radio remain enabled.");
  gRadioReady = startRadio();
  if (gRadioReady) sendDiscovery();
  else Serial.println("ESP-NOW initialization failed.");
  Serial.printf("Derek standalone MCU ready on channel %u. Touch, RF A-D or serial 1-4 starts shows; 0 rests.\n", kEspNowChannel);
}
void loop() {
  const uint32_t now = millis();
  updateRemote(now); updateSerial(); updateBoardButtons(now);
  uint8_t touchedSequence = kSequenceRest;
  if (touchUiPollSequence(touchedSequence) && touchedSequence < kSequenceCount) requestSequence(static_cast<SequenceId>(touchedSequence));
  uint8_t testAction = kTestNone;
  if (touchUiPollTest(testAction)) requestTest(testAction);
  if (gRadioReady && now - gLastDiscoveryAtMs >= kDiscoveryIntervalMs) { sendDiscovery(); gLastDiscoveryAtMs = now; }
  if (now - gLastUiAtMs >= kStatusPageIntervalMs) { showStatus(now); gLastUiAtMs = now; }
}
