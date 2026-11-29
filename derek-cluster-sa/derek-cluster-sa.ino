#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <Adafruit_PWMServoDriver.h>
#include <DFPlayerMini_Fast.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <soc/soc_caps.h>

#include "src/SAProtocol.h"

#ifndef ARDUINO_ARCH_ESP32
#error "This sketch targets ESP32-class boards."
#endif

// Standalone cluster firmware.  The pin/channel/LED order below intentionally
// matches derek-cluster.  Do not alter it without an explicit hardware remap.
namespace {
using namespace derek_sa;

constexpr bool kEnableSerialLogs = true;
constexpr uint8_t kMaxDerricks = 8;
constexpr uint8_t kMaxClusters = 15;
constexpr uint8_t kClusterIdPins[4] = {4, 5, 6, 7};
constexpr int8_t kI2cSdaPin = 8;
constexpr int8_t kI2cSclPin = 9;
constexpr int8_t kLedDataPin = 10;
constexpr int8_t kPirPins[3] = {11, 12, 13};
constexpr int8_t kPcaOePin = 14;
constexpr int8_t kDfPlayer2TxPin = 15;
constexpr int8_t kDfPlayer2RxPin = 16;
constexpr int8_t kDfPlayer1TxPin = 17;
constexpr int8_t kDfPlayer1RxPin = 18;
constexpr uint8_t kPanChannels[kMaxDerricks] = {0, 2, 4, 6, 8, 10, 12, 14};
constexpr uint8_t kLiftChannels[kMaxDerricks] = {1, 3, 5, 7, 9, 11, 13, 15};
constexpr uint8_t kPcaAddress = 0x40;
constexpr uint16_t kServoMinPulseUs = 500;
constexpr uint16_t kServoMaxPulseUs = 2500;
constexpr uint8_t kPixelsPerDerek = 4;  // spotlight x2, right eye, left eye
constexpr uint16_t kTotalPixels = kMaxDerricks * kPixelsPerDerek;
// Interval between servo/LED updates; each update writes every PCA9685 channel.
constexpr uint32_t kMotionUpdateMs = 40;
// When several Dereks in this cluster are told to raise at the same moment,
// each starts lifting this long after the previous one, in Derek order (1..8),
// so the cluster's supply never sees all lift servos start together.  Lowering
// is never delayed.  0 raises them all together.  Starts are only checked once
// per motion update (kMotionUpdateMs), so a stagger shorter than that starts
// some Dereks on the same update.
constexpr uint32_t kLiftRaiseStaggerMs = 20;
// Lift degrees moved per motion update.  Ramped is the normal slew (75 deg/s at 40 ms);
// immediate covers the whole 0-170 range in one update (a deliberate snap,
// used only when the MCU's Test screen has Speedramp unchecked).
constexpr uint8_t kLiftStepRampedDeg = 3;
constexpr uint8_t kLiftStepImmediateDeg = 170;
// Servo output follows the Halloween derek-cluster, which runs on this same
// hardware: angles map 0-180 deg to the pulse range for both axes (lift is
// only clamped to 170), a channel is written only when its pulse changes and
// then kServoRefreshPasses times successfully, and PCA9685 outputs are
// disabled through OE once every servo has been at its target for
// kServoSoftRestDelayMs, so idle servos do not hold against a load.
constexpr uint16_t kServoPwmFrequencyHz = 50;
constexpr uint8_t kServoAngleSpanDeg = 180;
constexpr uint8_t kPanMaxDeg = 180;
constexpr uint8_t kLiftMaxDeg = 170;
constexpr uint8_t kServoRefreshPasses = 3;
constexpr uint32_t kServoSoftRestDelayMs = 1000;
// Owed writes go out in small batches, as in Halloween: every
// kServoServiceIntervalMs, up to kServoDereksPerService Dereks (their pan and
// lift channels) in round-robin order, so the I2C bus never carries more than
// 4 writes at once.  8 Dereks / 2 per 5 ms = all serviced every 20 ms.  Raise
// the interval to space writes further apart; past 10 ms a full pass takes
// longer than one motion update and moves become coarser (each write still
// sends the latest angle).
constexpr uint32_t kServoServiceIntervalMs = 5;
constexpr uint8_t kServoDereksPerService = 2;
// Failed writes are counted per channel and logged at most once per interval.
constexpr uint32_t kServoErrorLogIntervalMs = 1000;
constexpr uint8_t kPcaChannelCount = 16;
constexpr uint32_t kStatusIntervalMs = 500;
constexpr uint8_t kBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

struct Color { uint8_t r; uint8_t g; uint8_t b; };
struct Pose { uint8_t pan; uint8_t lift; Color spot; Color right; Color left; };
struct SequenceStep { uint16_t durationMs; Pose poses[kMaxDerricks]; };
struct SequenceDefinition { uint16_t audioTrackA; uint16_t audioTrackB; const SequenceStep* steps; uint8_t stepCount; };
struct DerekState { Pose current; Pose target; bool liftWaiting; uint32_t liftStartAtMs; uint8_t liftStepDeg; };

constexpr Color kOff = {0, 0, 0};
constexpr Color kRed = {180, 0, 0};
constexpr Color kGreen = {0, 130, 0};
constexpr Color kGold = {190, 105, 0};
constexpr Color kWhite = {135, 135, 135};
constexpr Color kBlue = {0, 35, 180};
constexpr Pose kRestPose = {90, 0, kOff, kOff, kOff};

// MCU test-mode targets.  Lower pan values are assumed to look left; swap the
// two pan constants if the servos are mounted the other way.  Movement uses the
// normal slew in updateOutputs(), never a snap.
constexpr uint8_t kTestLiftUp = 150;
constexpr uint8_t kTestLiftDown = 0;
constexpr uint8_t kTestPanLeft = 30;
constexpr uint8_t kTestPanRight = 150;

// A step supplies a pose for all eight Dereks.  This is the compact sequence
// language: a sequence is audio cues plus a timed list of complete poses.
// Later choreography can add steps without changing the radio protocol.
#define P(PAN, LIFT, C) {PAN, LIFT, C, C, C}
constexpr SequenceStep kRestSteps[] = {{1000, {P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff), P(90, 0, kOff)}}};
constexpr SequenceStep kChristmasSteps[] = {
  {900, {P(90, 0, kRed), P(90, 0, kGreen), P(90, 0, kRed), P(90, 0, kGreen), P(90, 0, kRed), P(90, 0, kGreen), P(90, 0, kRed), P(90, 0, kGreen)}},
  {1600, {P(60, 150, kRed), P(75, 150, kGreen), P(90, 150, kRed), P(105, 150, kGreen), P(120, 150, kRed), P(105, 150, kGreen), P(90, 150, kRed), P(75, 150, kGreen)}},
  {1800, {P(120, 150, kGreen), P(105, 150, kRed), P(90, 150, kGreen), P(75, 150, kRed), P(60, 150, kGreen), P(75, 150, kRed), P(90, 150, kGreen), P(105, 150, kRed)}}};
constexpr SequenceStep kShoppingSteps[] = {
  {1000, {P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold), P(90, 0, kGold)}},
  {1300, {P(50, 145, kGold), P(50, 145, kGold), P(50, 145, kGold), P(50, 145, kGold), P(130, 145, kGold), P(130, 145, kGold), P(130, 145, kGold), P(130, 145, kGold)}},
  {1300, {P(130, 145, kGold), P(130, 145, kGold), P(130, 145, kGold), P(130, 145, kGold), P(50, 145, kGold), P(50, 145, kGold), P(50, 145, kGold), P(50, 145, kGold)}}};
constexpr SequenceStep kThankYouSteps[] = {
  {900, {P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue), P(90, 0, kBlue)}},
  {1800, {P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite), P(90, 165, kWhite)}},
  {1200, {P(75, 150, kGold), P(105, 150, kGold), P(75, 150, kGold), P(105, 150, kGold), P(75, 150, kGold), P(105, 150, kGold), P(75, 150, kGold), P(105, 150, kGold)}}};
constexpr SequenceStep kHelperSteps[] = {
  {800, {P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen), P(90, 0, kGreen)}},
  {1200, {P(45, 155, kGreen), P(65, 155, kRed), P(85, 155, kGreen), P(105, 155, kRed), P(125, 155, kGreen), P(105, 155, kRed), P(85, 155, kGreen), P(65, 155, kRed)}},
  {1200, {P(135, 155, kRed), P(115, 155, kGreen), P(95, 155, kRed), P(75, 155, kGreen), P(55, 155, kRed), P(75, 155, kGreen), P(95, 155, kRed), P(115, 155, kGreen)}}};
#undef P

constexpr SequenceDefinition kSequences[kSequenceCount] = {
  {0, 0, kRestSteps, 1}, {1, 2, kChristmasSteps, 3}, {3, 4, kShoppingSteps, 3},
  {5, 6, kThankYouSteps, 3}, {7, 8, kHelperSteps, 3},
};

DerekState gDerricks[kMaxDerricks];
Adafruit_PWMServoDriver gPca(kPcaAddress, Wire);
Adafruit_NeoPixel gPixels(kTotalPixels, kLedDataPin, NEO_GRB + NEO_KHZ800);
HardwareSerial gDf1Serial(1), gDf2Serial(2);
DFPlayerMini_Fast gDf1, gDf2;
// gDf*Responding only reports health: DFPlayerMini_Fast::begin() always
// succeeds, and a player still booting may miss the setup probe, so playback
// is attempted either way.
bool gPcaReady = false, gDf1Responding = false, gDf2Responding = false, gRadioReady = false;
uint8_t gClusterId = 0, gPirBits = 0, gRunningSequence = kSequenceRest, gStepIndex = 0;
uint16_t gLastCommandId = 0;
uint32_t gStepStartedAtMs = 0, gLastMotionAtMs = 0, gLastStatusAtMs = 0, gLastServoErrorLogAtMs = 0;
uint16_t gServoWriteFailures[kPcaChannelCount] = {};  // since the last log line
uint16_t gServoTicks[kPcaChannelCount] = {};           // last requested pulse per channel
uint8_t gServoPassesLeft[kPcaChannelCount] = {};       // successful writes still owed
bool gServoPwmEnabled = false;                         // PCA9685 OE asserted
bool gServosMoving = false;                            // set by updateOutputs()
uint8_t gNextServoDerek = 0;                           // round-robin position
uint32_t gLastServoActivityAtMs = 0, gLastServoServiceAtMs = 0;
uint8_t gControllerMac[6] = {};
bool gControllerKnown = false;
portMUX_TYPE gCommandMux = portMUX_INITIALIZER_UNLOCKED;
CommandPacket gPendingCommand = {};
volatile bool gHasPendingCommand = false;

uint8_t clampAngle(uint8_t value, uint8_t maximum) { return value > maximum ? maximum : value; }
bool ensurePeer(const uint8_t* mac) {
  if (esp_now_is_peer_exist(mac)) return true;
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = kEspNowChannel;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}
uint16_t angleToTicks(uint8_t angle, uint8_t maximum) {
  const uint32_t pulseUs = map(clampAngle(angle, maximum), 0, kServoAngleSpanDeg, kServoMinPulseUs, kServoMaxPulseUs);
  return static_cast<uint16_t>(min<uint32_t>((pulseUs * kServoPwmFrequencyHz * 4096UL + 500000UL) / 1000000UL, 4095UL));
}
// Records the wanted angle; serviceServos() writes it only if the pulse changed.
void setServoAngle(uint8_t channel, uint8_t angle, uint8_t maximum) {
  const uint16_t ticks = angleToTicks(angle, maximum);
  if (ticks == gServoTicks[channel]) return;
  gServoTicks[channel] = ticks; gServoPassesLeft[channel] = kServoRefreshPasses;
}
void setServoPwmEnabled(bool enabled) {
  if (!gPcaReady || gServoPwmEnabled == enabled) return;
  digitalWrite(kPcaOePin, enabled ? LOW : HIGH); gServoPwmEnabled = enabled;
}
bool derekOwesWrites(uint8_t derek) { return gServoPassesLeft[kPanChannels[derek]] || gServoPassesLeft[kLiftChannels[derek]]; }
// setPWM() returns 0 on ACK; a failed write stays owed and is retried later.
void writeOwedChannel(uint8_t channel) {
  if (!gPcaReady || !gServoPassesLeft[channel]) return;
  if (gPca.setPWM(channel, 0, gServoTicks[channel]) == 0) --gServoPassesLeft[channel];
  else if (gServoWriteFailures[channel] < UINT16_MAX) ++gServoWriteFailures[channel];
}
// Called every loop.  Every kServoServiceIntervalMs, writes the owed channels
// of the next kServoDereksPerService Dereks that owe any, enables the outputs
// after the writes, and soft-rests once nothing has moved or been owed for
// kServoSoftRestDelayMs.
void serviceServos(uint32_t nowMs) {
  if (nowMs - gLastServoServiceAtMs < kServoServiceIntervalMs) return;
  gLastServoServiceAtMs = nowMs;
  bool pending = false;
  for (uint8_t i = 0; i < kMaxDerricks && !pending; ++i) pending = derekOwesWrites(i);
  uint8_t serviced = 0;
  for (uint8_t checked = 0; pending && checked < kMaxDerricks && serviced < kServoDereksPerService; ++checked) {
    const uint8_t derek = gNextServoDerek;
    gNextServoDerek = (gNextServoDerek + 1) % kMaxDerricks;
    if (!derekOwesWrites(derek)) continue;
    writeOwedChannel(kPanChannels[derek]); writeOwedChannel(kLiftChannels[derek]);
    ++serviced;
  }
  if (pending || gServosMoving) { setServoPwmEnabled(true); gLastServoActivityAtMs = nowMs; }
  else if (gServoPwmEnabled && nowMs - gLastServoActivityAtMs >= kServoSoftRestDelayMs) setServoPwmEnabled(false);
}
void logServoWriteFailures(uint32_t nowMs) {
  if (!kEnableSerialLogs || nowMs - gLastServoErrorLogAtMs < kServoErrorLogIntervalMs) return;
  gLastServoErrorLogAtMs = nowMs;
  bool any = false;
  for (uint8_t ch = 0; ch < kPcaChannelCount; ++ch) {
    if (!gServoWriteFailures[ch]) continue;
    if (!any) { Serial.print("PCA9685 write failures (channel:count):"); any = true; }
    Serial.printf(" %u:%u", ch, gServoWriteFailures[ch]); gServoWriteFailures[ch] = 0;
  }
  if (any) Serial.println();
}
uint8_t moveToward(uint8_t current, uint8_t target, uint8_t amount) { return current < target ? min<uint16_t>(current + amount, target) : (current > target ? max<int16_t>(current - amount, target) : current); }
// Call after changing targets.  A Derek whose lift target changed upward waits
// its turn (kLiftRaiseStaggerMs after the previous raiser); one whose target
// changed downward moves at once.  Unchanged targets keep any pending start.
void staggerLiftRaises(const uint8_t previousLiftTargets[kMaxDerricks], uint32_t nowMs) {
  uint32_t startAtMs = nowMs;
  for (uint8_t i = 0; i < kMaxDerricks; ++i) {
    DerekState& d = gDerricks[i];
    if (d.target.lift == previousLiftTargets[i]) continue;
    if (d.target.lift > d.current.lift) { d.liftWaiting = true; d.liftStartAtMs = startAtMs; startAtMs += kLiftRaiseStaggerMs; }
    else d.liftWaiting = false;
  }
}
void setTargets(const Pose poses[kMaxDerricks], uint32_t nowMs) {
  uint8_t previousLift[kMaxDerricks];
  for (uint8_t i = 0; i < kMaxDerricks; ++i) { previousLift[i] = gDerricks[i].target.lift; gDerricks[i].target = poses[i]; gDerricks[i].liftStepDeg = kLiftStepRampedDeg; }
  staggerLiftRaises(previousLift, nowMs);
}
void applyStep(uint8_t index, uint32_t nowMs) { const SequenceDefinition& sequence = kSequences[gRunningSequence]; setTargets(sequence.steps[index].poses, nowMs); }
void playAudio(const SequenceDefinition& sequence) { if (sequence.audioTrackA) gDf1.play(sequence.audioTrackA); if (sequence.audioTrackB) gDf2.play(sequence.audioTrackB); }
void startSequence(uint8_t sequenceId, uint16_t commandId, uint32_t nowMs) {
  gRunningSequence = sequenceId < kSequenceCount ? sequenceId : kSequenceRest;
  gLastCommandId = commandId; gStepIndex = 0; gStepStartedAtMs = nowMs;
  applyStep(0, nowMs); playAudio(kSequences[gRunningSequence]);
  if (kEnableSerialLogs) { Serial.printf("SA sequence %u, command %u\n", gRunningSequence, commandId); }
}
void advanceSequence(uint32_t nowMs) {
  const SequenceDefinition& sequence = kSequences[gRunningSequence];
  if (gRunningSequence == kSequenceRest || (nowMs - gStepStartedAtMs) < sequence.steps[gStepIndex].durationMs) return;
  gStepIndex = (gStepIndex + 1) % sequence.stepCount; gStepStartedAtMs = nowMs; applyStep(gStepIndex, nowMs);
}
void updateOutputs(uint32_t nowMs) {
  if (nowMs - gLastMotionAtMs < kMotionUpdateMs) return; gLastMotionAtMs = nowMs;
  bool moving = false;
  for (uint8_t i = 0; i < kMaxDerricks; ++i) {
    DerekState& d = gDerricks[i]; d.current.pan = moveToward(d.current.pan, d.target.pan, 4);
    if (d.liftWaiting && static_cast<int32_t>(nowMs - d.liftStartAtMs) >= 0) d.liftWaiting = false;
    if (!d.liftWaiting) d.current.lift = moveToward(d.current.lift, d.target.lift, d.liftStepDeg);
    if (d.liftWaiting || d.current.pan != d.target.pan || d.current.lift != d.target.lift) moving = true;
    setServoAngle(kPanChannels[i], d.current.pan, kPanMaxDeg); setServoAngle(kLiftChannels[i], d.current.lift, kLiftMaxDeg);
    d.current.spot = d.target.spot; d.current.right = d.target.right; d.current.left = d.target.left;
    const uint16_t p = i * kPixelsPerDerek; gPixels.setPixelColor(p, d.current.spot.r, d.current.spot.g, d.current.spot.b); gPixels.setPixelColor(p + 1, d.current.spot.r, d.current.spot.g, d.current.spot.b); gPixels.setPixelColor(p + 2, d.current.right.r, d.current.right.g, d.current.right.b); gPixels.setPixelColor(p + 3, d.current.left.r, d.current.left.g, d.current.left.b);
  }
  gServosMoving = moving;  // serviceServos() writes the queued angles in batches
  gPixels.show();
}
// A test action stops any running sequence and changes one aspect (lift, pan
// or color) of every Derek, keeping the rest of each Derek's current target.
// Up/Down honor kTestFlagNoRamp (the MCU's Speedramp checkbox unchecked).
void applyTest(uint8_t argument, uint16_t commandId, uint32_t nowMs) {
  const uint8_t action = argument & kTestActionMask;
  const bool immediate = (argument & kTestFlagNoRamp) != 0;
  if (action == kTestNone || action >= kTestActionCount) return;
  gRunningSequence = kSequenceRest; gLastCommandId = commandId;
  const Color colors[] = {kRed, kGreen, kBlue, kWhite, kOff};  // kTestRed..kTestOff
  uint8_t previousLift[kMaxDerricks];
  for (uint8_t i = 0; i < kMaxDerricks; ++i) {
    Pose& t = gDerricks[i].target;
    previousLift[i] = t.lift;
    if (action == kTestUp || action == kTestDown) gDerricks[i].liftStepDeg = immediate ? kLiftStepImmediateDeg : kLiftStepRampedDeg;
    switch (action) {
      case kTestUp: t.lift = kTestLiftUp; break;
      case kTestDown: t.lift = kTestLiftDown; break;
      case kTestLeft: t.pan = kTestPanLeft; break;
      case kTestRight: t.pan = kTestPanRight; break;
      default: t.spot = t.right = t.left = colors[action - kTestRed]; break;
    }
  }
  staggerLiftRaises(previousLift, nowMs);
  if (kEnableSerialLogs) Serial.printf("SA test action %u%s, command %u\n", action, immediate ? " (no ramp)" : "", commandId);
}
void readPir() { gPirBits = 0; for (uint8_t i = 0; i < 3; ++i) if (digitalRead(kPirPins[i]) == HIGH) gPirBits |= 1 << i; }
void sendStatus() {
  StatusPacket status = {kProtocolMagic, kProtocolVersion, kPacketStatus, gClusterId, gRunningSequence, gLastCommandId, gPirBits, static_cast<uint16_t>((gPcaReady ? 1 : 0) | (gDf1Responding ? 2 : 0) | (gDf2Responding ? 4 : 0)), millis()};
  if (!gRadioReady) return;
  esp_now_send(gControllerKnown ? gControllerMac : kBroadcastMac, reinterpret_cast<const uint8_t*>(&status), sizeof(status));
}
void processCommand(uint32_t nowMs) {
  CommandPacket command = {}; bool ready = false; portENTER_CRITICAL(&gCommandMux); if (gHasPendingCommand) { command = gPendingCommand; gHasPendingCommand = false; ready = true; } portEXIT_CRITICAL(&gCommandMux);
  if (!ready || (command.clusterId != gClusterId && command.clusterId != kBroadcastClusterId)) return;
  if (gControllerKnown) ensurePeer(gControllerMac);
  if (command.kind == kPacketPlaySequence) startSequence(command.sequenceId, command.commandId, nowMs);
  else if (command.kind == kPacketRest) startSequence(kSequenceRest, command.commandId, nowMs);
  else if (command.kind == kPacketTest) applyTest(command.sequenceId, command.commandId, nowMs);
  if (command.kind == kPacketDiscover) sendStatus();
}
#if ESP_ARDUINO_VERSION_MAJOR >= 3
void onReceive(const esp_now_recv_info_t* info, const uint8_t* data, int len) { const uint8_t* mac = info ? info->src_addr : nullptr;
#else
void onReceive(const uint8_t* mac, const uint8_t* data, int len) {
#endif
  if (!mac || !isValidHeader(data, len) || len != sizeof(CommandPacket)) return;
  CommandPacket command = {}; memcpy(&command, data, sizeof(command));
  portENTER_CRITICAL(&gCommandMux); gPendingCommand = command; memcpy(gControllerMac, mac, sizeof(gControllerMac)); gControllerKnown = true; gHasPendingCommand = true; portEXIT_CRITICAL(&gCommandMux);
}
bool startRadio() {
  WiFi.mode(WIFI_STA); WiFi.disconnect(false, true);
#if SOC_WIFI_SUPPORT_5G
  WiFi.setBandMode(WIFI_BAND_MODE_2G_ONLY);
#endif
  if (esp_wifi_set_channel(kEspNowChannel, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
  if (esp_now_init() != ESP_OK || !ensurePeer(kBroadcastMac)) return false;
  esp_now_register_recv_cb(onReceive);
  return true;
}
bool probeDfPlayer(DFPlayerMini_Fast& player) { player.volume(22); return player.currentVolume() >= 0; }
}  // namespace

// setup() and loop() must have external linkage for the Arduino core to find them.
void setup() {
  if (kEnableSerialLogs) Serial.begin(115200);
#if ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  // Serial is the S3's USB CDC.  With a USB host attached but no terminal
  // reading, a full TX buffer makes each print block for up to ~2 s, which
  // stalled commands after a burst of button presses until reboot.  Drop log
  // output instead of waiting.
  Serial.setTxTimeoutMs(0);
#endif
  for (uint8_t i = 0; i < 4; ++i) { pinMode(kClusterIdPins[i], INPUT_PULLUP); if (digitalRead(kClusterIdPins[i]) == LOW) gClusterId |= 1 << i; }
  if (gClusterId >= kMaxClusters) gClusterId = 0;
  for (int8_t pin : kPirPins) pinMode(pin, INPUT);
  // Outputs stay disabled until the first rest-pose pulses are written.
  pinMode(kPcaOePin, OUTPUT); digitalWrite(kPcaOePin, HIGH);
  Wire.begin(kI2cSdaPin, kI2cSclPin); Wire.setClock(400000);
  gPcaReady = gPca.begin();  // Adafruit's begin() returns false when nothing ACKs at kPcaAddress.
  if (gPcaReady) gPca.setPWMFreq(50); else Serial.println("PCA9685 not found; servos disabled.");
  gPixels.begin(); gPixels.clear(); gPixels.show();
  gDf1Serial.begin(9600, SERIAL_8N1, kDfPlayer1RxPin, kDfPlayer1TxPin); gDf2Serial.begin(9600, SERIAL_8N1, kDfPlayer2RxPin, kDfPlayer2TxPin);
  gDf1.begin(gDf1Serial); gDf2.begin(gDf2Serial);
  gDf1Responding = probeDfPlayer(gDf1); gDf2Responding = probeDfPlayer(gDf2);
  if (!gDf1Responding || !gDf2Responding) Serial.printf("DFPlayer replies: 1=%s 2=%s\n", gDf1Responding ? "yes" : "no", gDf2Responding ? "yes" : "no");
  for (DerekState& d : gDerricks) { d.current = d.target = kRestPose; d.liftStepDeg = kLiftStepRampedDeg; }
  gRadioReady = startRadio();
  if (!gRadioReady) Serial.println("ESP-NOW initialization failed; running local rest only.");
  startSequence(kSequenceRest, 0, millis());
  Serial.printf("Derek SA cluster %u ready on channel %u\n", gClusterId, kEspNowChannel);
}
void loop() { const uint32_t now = millis(); readPir(); processCommand(now); advanceSequence(now); updateOutputs(now); serviceServos(now); logServoWriteFailures(now); if (now - gLastStatusAtMs >= kStatusIntervalMs) { sendStatus(); gLastStatusAtMs = now; } }
