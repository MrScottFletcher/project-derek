// Waveshare ESP32-C5-Touch-LCD-3.5 back-header GPIO / EXIO tester.
//
// Shows the live level of every testable pin on the back header as a tile.
// A tile flashes yellow and its change counter increments whenever its level
// changes.  Tap a tile to cycle its mode (input with pull-up / pull-down,
// output low / high) so a pin can be checked with a jumper to G or 3V3, or
// with a meter.  Every change is also logged to the USB serial monitor.
//
// Standalone test app: not part of the Derek firmware.

#include <Arduino.h>
#include <Wire.h>
#include <esp_system.h>
#define LV_CONF_INCLUDE_SIMPLE
#include <lvgl.h>

#include "src/Board_IO.h"
#include "src/Display.h"

namespace {

constexpr const char *kVersion = "v1";
constexpr uint32_t kGpioPollMs = 10;
constexpr uint32_t kExioPollMs = 20;
constexpr uint32_t kAdcPollMs = 250;
constexpr uint32_t kFooterMs = 1000;
constexpr uint32_t kFlashMs = 500;

enum class Source : uint8_t { Gpio, Exio, ExioAdc };
enum class Mode : uint8_t { InPullUp, InPullDown, InFloat, OutLow, OutHigh };

struct TestPin {
  const char *name;
  Source source;
  uint8_t number;   // GPIO number, or EXIO bit
  bool canOutput;   // false: read-only (BOOT, PWR, ADC)
  Mode mode;
  int8_t level;     // -1 unknown, 0 LOW, 1 HIGH
  uint32_t changes;
  uint32_t flashUntilMs;
  uint8_t drawn;    // last drawn visual state, to redraw only on change
  uint32_t drawnChanges;
  lv_obj_t *tile, *modeLabel, *stateLabel, *countLabel;
};

// Header pins per Waveshare's back-header silkscreen.  TX/RX are UART0
// (GPIO11/12); Serial is USB CDC so they are free.  SCL/SDA (GPIO26/27) are
// the board I2C bus that runs the display and expander, so they are not
// toggled; the footer lists the devices found on that bus instead.  The
// "ADC" header pin is not documented: the tester shows the expander's ADC
// register and the unassigned GPIOs so whichever one it reaches shows up.
TestPin gPins[] = {
    // Header GPIOs
    {"GPIO0", Source::Gpio, 0, true, Mode::InPullUp},
    {"GPIO1", Source::Gpio, 1, true, Mode::InPullUp},
    {"GPIO9", Source::Gpio, 9, true, Mode::InPullUp},
    {"TX 11", Source::Gpio, 11, true, Mode::InPullUp},
    {"RX 12", Source::Gpio, 12, true, Mode::InPullUp},
    {"BOOT28", Source::Gpio, 28, false, Mode::InPullUp},
    // Expander header pins E8-E15, plus the PWR button (EXIO6)
    {"E8", Source::Exio, 8, true, Mode::InFloat},
    {"E9", Source::Exio, 9, true, Mode::InFloat},
    {"E10", Source::Exio, 10, true, Mode::InFloat},
    {"E11", Source::Exio, 11, true, Mode::InFloat},
    {"E12", Source::Exio, 12, true, Mode::InFloat},
    {"E13", Source::Exio, 13, true, Mode::InFloat},
    {"E14", Source::Exio, 14, true, Mode::InFloat},
    {"E15", Source::Exio, 15, true, Mode::InFloat},
    {"PWR", Source::Exio, BOARD_PWR_BUTTON_EXIO, false, Mode::InFloat},
    // Finding the ADC pin: expander ADC and the GPIOs the board leaves unused
    {"ADC exp", Source::ExioAdc, 0, false, Mode::InFloat},
    {"GPIO4", Source::Gpio, 4, true, Mode::InPullUp},
    {"GPIO10", Source::Gpio, 10, true, Mode::InPullUp},
    {"GPIO23", Source::Gpio, 23, true, Mode::InPullUp},
    {"GPIO24", Source::Gpio, 24, true, Mode::InPullUp},
    {"GPIO25", Source::Gpio, 25, true, Mode::InPullUp},
};
constexpr uint8_t kPinCount = sizeof(gPins) / sizeof(gPins[0]);

struct Section { const char *title; uint8_t first, count; };
constexpr Section kSections[] = {
    {"Header GPIO", 0, 6},
    {"Expander E8-E15 (no pulls: floating inputs may flicker)", 6, 9},
    {"ADC pin search / other GPIO", 15, 6},
};

// GPIOs owned by the board (LCD SPI 2/5-8, touch INT 3, USB 13/14,
// flash/PSRAM 15-22, I2C 26/27).  A table entry on one of these is a bug.
constexpr bool isBoardGpio(uint8_t pin) {
  return (pin >= 2 && pin <= 3) || (pin >= 5 && pin <= 8) || pin == 13 || pin == 14 ||
         (pin >= 15 && pin <= 22) || pin == 26 || pin == 27 || pin > 28;
}

bool gUi = false;
bool gExioOk = false;
uint32_t gExioErrors = 0;
uint16_t gAdcValue = 0;
bool gAdcOk = false;
lv_obj_t *gI2cLabel = nullptr;
lv_obj_t *gStatusLabel = nullptr;
char gI2cText[96] = "I2C: scanning";

const char *modeText(Mode mode) {
  switch (mode) {
    case Mode::InPullUp: return "IN PU";
    case Mode::InPullDown: return "IN PD";
    case Mode::InFloat: return "IN";
    case Mode::OutLow: return "OUT L";
    case Mode::OutHigh: return "OUT H";
  }
  return "?";
}
bool isOutput(Mode mode) { return mode == Mode::OutLow || mode == Mode::OutHigh; }

const char *resetText(esp_reset_reason_t reason) {
  switch (reason) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "RST pin";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: case ESP_RST_TASK_WDT: case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_USB: return "USB";
    default: return "other";
  }
}

void applyMode(TestPin &pin) {
  const bool high = pin.mode == Mode::OutHigh;
  if (pin.source == Source::Gpio) {
    if (isBoardGpio(pin.number)) return;
    switch (pin.mode) {
      case Mode::InPullUp: pinMode(pin.number, INPUT_PULLUP); break;
      case Mode::InPullDown: pinMode(pin.number, INPUT_PULLDOWN); break;
      case Mode::InFloat: pinMode(pin.number, INPUT); break;
      default: digitalWrite(pin.number, high); pinMode(pin.number, OUTPUT); digitalWrite(pin.number, high); break;
    }
  } else if (pin.source == Source::Exio && pin.canOutput) {
    // Set the level before switching to output so the pin does not glitch.
    if (isOutput(pin.mode)) Board_IO_SetOutput(pin.number, high);
    if (!Board_IO_SetHeaderMode(pin.number, isOutput(pin.mode))) Serial.printf("%s: mode write failed\n", pin.name);
  }
  pin.level = -1;  // re-read; a mode change does not count as a level change
}

void nextMode(TestPin &pin) {
  if (!pin.canOutput) return;
  const bool gpio = pin.source == Source::Gpio;
  switch (pin.mode) {
    case Mode::InPullUp: pin.mode = Mode::InPullDown; break;
    case Mode::InPullDown: pin.mode = Mode::OutLow; break;
    case Mode::InFloat: pin.mode = Mode::OutLow; break;
    case Mode::OutLow: pin.mode = Mode::OutHigh; break;
    case Mode::OutHigh: pin.mode = gpio ? Mode::InPullUp : Mode::InFloat; break;
  }
  applyMode(pin);
  Serial.printf("%s mode -> %s\n", pin.name, modeText(pin.mode));
}

void setLevel(TestPin &pin, bool high, uint32_t now) {
  const int8_t level = high ? 1 : 0;
  if (pin.level == level) return;
  if (pin.level >= 0) {
    ++pin.changes;
    pin.flashUntilMs = now + kFlashMs;
    Serial.printf("%s -> %s  (%s, change %lu)\n", pin.name, high ? "HIGH" : "LOW", modeText(pin.mode),
                  static_cast<unsigned long>(pin.changes));
  } else {
    Serial.printf("%s = %s  (%s)\n", pin.name, high ? "HIGH" : "LOW", modeText(pin.mode));
  }
  pin.level = level;
}

void pollGpio(uint32_t now) {
  for (TestPin &pin : gPins) {
    if (pin.source != Source::Gpio) continue;
    setLevel(pin, isOutput(pin.mode) ? pin.mode == Mode::OutHigh : digitalRead(pin.number) == HIGH, now);
  }
}

void pollExio(uint32_t now) {
  uint16_t bits = 0;
  gExioOk = Board_IO_ReadInputs(bits);
  if (!gExioOk) { ++gExioErrors; return; }
  for (TestPin &pin : gPins) {
    if (pin.source != Source::Exio) continue;
    setLevel(pin, isOutput(pin.mode) ? pin.mode == Mode::OutHigh : ((bits >> pin.number) & 1U) != 0, now);
  }
}

void pollAdc() {
  uint16_t value = 0;
  gAdcOk = Board_IO_ReadAdc(value);
  if (gAdcOk && value != gAdcValue) {
    const int diff = static_cast<int>(value) - static_cast<int>(gAdcValue);
    if (diff > 8 || diff < -8) Serial.printf("ADC exp = %u\n", value);  // ignore noise in the log
    gAdcValue = value;
  }
}

void scanI2c() {
  int len = snprintf(gI2cText, sizeof(gI2cText), "I2C (26/27):");
  for (uint8_t addr = 1; addr < 127; ++addr) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0 && len < static_cast<int>(sizeof(gI2cText)) - 6)
      len += snprintf(gI2cText + len, sizeof(gI2cText) - len, " 0x%02X", addr);
  }
  Serial.println(gI2cText);
}

// ---------------------------------------------------------------- UI -------
constexpr lv_coord_t kTileW = 100, kTileH = 46, kTileStep = 50, kColStep = 105, kLeft = 5;
constexpr uint32_t kBg = 0x10233a, kHighColor = 0x1e8449, kLowColor = 0x34495e, kUnknownColor = 0x555555;
constexpr uint32_t kFlashColor = 0xffd800, kOutputColor = 0xe67e22, kErrorColor = 0x9a222b;

void tileEvent(lv_event_t *event) {
  const uint8_t index = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  if (index < kPinCount) nextMode(gPins[index]);
}

lv_obj_t *makeLabel(lv_obj_t *parent, lv_align_t align, uint32_t color) {
  lv_obj_t *label = lv_label_create(parent);
  lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
  lv_label_set_text(label, "");
  lv_obj_align(label, align, 0, 0);
  return label;
}

void makeTile(uint8_t index, lv_coord_t x, lv_coord_t y) {
  TestPin &pin = gPins[index];
  lv_obj_t *tile = lv_obj_create(lv_scr_act());
  lv_obj_set_pos(tile, x, y);
  lv_obj_set_size(tile, kTileW, kTileH);
  lv_obj_set_style_pad_all(tile, 3, 0);
  lv_obj_set_style_radius(tile, 6, 0);
  lv_obj_set_style_border_width(tile, 0, 0);
  lv_obj_set_style_bg_color(tile, lv_color_hex(kUnknownColor), 0);
  lv_obj_clear_flag(tile, LV_OBJ_FLAG_SCROLLABLE);
  if (pin.canOutput) lv_obj_add_event_cb(tile, tileEvent, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(index)));
  else lv_obj_clear_flag(tile, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_t *name = makeLabel(tile, LV_ALIGN_TOP_LEFT, 0xffffff);
  lv_label_set_text(name, pin.name);
  pin.modeLabel = makeLabel(tile, LV_ALIGN_TOP_RIGHT, 0xbfe8f0);
  pin.stateLabel = makeLabel(tile, LV_ALIGN_BOTTOM_LEFT, 0xffffff);
  pin.countLabel = makeLabel(tile, LV_ALIGN_BOTTOM_RIGHT, 0xbfe8f0);
  pin.tile = tile;
  pin.drawn = 0xFF;
}

void buildUi() {
  lv_obj_t *screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_hex(kBg), 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *title = lv_label_create(screen);
  lv_label_set_text_fmt(title, "C5 header pin test %s  -  tap = mode", kVersion);
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_set_pos(title, kLeft, 6);

  lv_coord_t y = 30;
  for (const Section &section : kSections) {
    lv_obj_t *heading = lv_label_create(screen);
    lv_label_set_long_mode(heading, LV_LABEL_LONG_DOT);
    lv_obj_set_width(heading, LCD_WIDTH - 2 * kLeft);
    lv_label_set_text(heading, section.title);
    lv_obj_set_style_text_color(heading, lv_color_hex(kFlashColor), 0);
    lv_obj_set_pos(heading, kLeft, y);
    y += 17;
    for (uint8_t i = 0; i < section.count; ++i) makeTile(section.first + i, kLeft + (i % 3) * kColStep, y + (i / 3) * kTileStep);
    y += ((section.count + 2) / 3) * kTileStep + 2;
  }
  gI2cLabel = lv_label_create(screen);
  lv_obj_set_style_text_color(gI2cLabel, lv_color_hex(0xbfe8f0), 0);
  lv_obj_set_pos(gI2cLabel, kLeft, y + 1);
  gStatusLabel = lv_label_create(screen);
  lv_obj_set_style_text_color(gStatusLabel, lv_color_hex(0xbfe8f0), 0);
  lv_obj_set_pos(gStatusLabel, kLeft, y + 19);
}

void drawTile(TestPin &pin, uint32_t now) {
  if (!pin.tile) return;
  const bool flashing = static_cast<int32_t>(pin.flashUntilMs - now) > 0;
  if (pin.source == Source::ExioAdc) {
    if (pin.drawn == gAdcOk && pin.drawnChanges == gAdcValue) return;
    pin.drawn = gAdcOk;
    pin.drawnChanges = gAdcValue;
    lv_obj_set_style_bg_color(pin.tile, lv_color_hex(gAdcOk ? kLowColor : kErrorColor), 0);
    lv_label_set_text_fmt(pin.stateLabel, gAdcOk ? "%u" : "ERR", gAdcValue);
    lv_label_set_text(pin.modeLabel, "raw");
    return;
  }
  const bool error = pin.source == Source::Exio && !gExioOk;
  // Visual state: level (2 bits) | mode (3 bits) | flash | error.
  const uint8_t key = static_cast<uint8_t>((pin.level + 1) | (static_cast<uint8_t>(pin.mode) << 2) | (flashing << 5) | (error << 6));
  if (key == pin.drawn && pin.drawnChanges == pin.changes) return;
  pin.drawn = key;
  pin.drawnChanges = pin.changes;

  const uint32_t fill = error ? kErrorColor : pin.level < 0 ? kUnknownColor : pin.level ? kHighColor : kLowColor;
  lv_obj_set_style_bg_color(pin.tile, lv_color_hex(fill), 0);
  if (flashing) {
    lv_obj_set_style_border_color(pin.tile, lv_color_hex(kFlashColor), 0);
    lv_obj_set_style_border_width(pin.tile, 4, 0);
  } else if (isOutput(pin.mode)) {
    lv_obj_set_style_border_color(pin.tile, lv_color_hex(kOutputColor), 0);
    lv_obj_set_style_border_width(pin.tile, 2, 0);
  } else {
    lv_obj_set_style_border_width(pin.tile, 0, 0);
  }
  lv_label_set_text(pin.modeLabel, modeText(pin.mode));
  lv_label_set_text(pin.stateLabel, error ? "ERR" : pin.level < 0 ? "--" : pin.level ? "HIGH" : "LOW");
  lv_label_set_text_fmt(pin.countLabel, "x%lu", static_cast<unsigned long>(pin.changes));
}

void drawFooter(uint32_t now) {
  lv_label_set_text(gI2cLabel, gI2cText);
  lv_label_set_text_fmt(gStatusLabel, "Reset: %s  Up %lus  EXIO err %lu", resetText(esp_reset_reason()),
                        static_cast<unsigned long>(now / 1000), static_cast<unsigned long>(gExioErrors));
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // do not block when no serial monitor is open
  Serial.printf("\nWaveshare C5 header pin test %s\n", kVersion);
  for (TestPin &pin : gPins) {
    if (pin.source == Source::Gpio && isBoardGpio(pin.number)) Serial.printf("WARNING: %s is a board GPIO; skipped\n", pin.name);
  }
  gUi = displayBegin();
  if (!gUi) Serial.println("Display unavailable; logging pin changes to serial only.");
  else if (!displayTouchReady()) Serial.println("Touch unavailable; pin modes stay at their defaults.");
  for (TestPin &pin : gPins) applyMode(pin);
  scanI2c();
  if (gUi) buildUi();
  Serial.println("Ready. Jumper a header pin to G or 3V3 and watch its tile.");
}

void loop() {
  static uint32_t lastGpio = 0, lastExio = 0, lastAdc = 0, lastFooter = 0;
  const uint32_t now = millis();
  if (now - lastGpio >= kGpioPollMs) { lastGpio = now; pollGpio(now); }
  if (now - lastExio >= kExioPollMs) { lastExio = now; pollExio(now); }
  if (now - lastAdc >= kAdcPollMs) { lastAdc = now; pollAdc(); }
  if (gUi) {
    for (TestPin &pin : gPins) drawTile(pin, now);
    if (now - lastFooter >= kFooterMs) { lastFooter = now; drawFooter(now); }
    displayService();
  }
  delay(1);  // yield to the idle task
}
