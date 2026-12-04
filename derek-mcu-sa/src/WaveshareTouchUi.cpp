// Adapted from Waveshare ESP32-C5-Touch-LCD-3.5 Arduino 07_lvgl_demo.
// Copyright Waveshare; licensed under Apache-2.0 (see WAVESHARE-LICENSE.txt).
#include <Arduino.h>
#include "WaveshareTouchUi.h"
#define LV_CONF_INCLUDE_SIMPLE
#include <lvgl.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <driver/spi_master.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_panel_io_interface.h>
#include "Board_IO.h"
#include "Touch_FT6336.h"
#include "SAProtocol.h"

#define LCD_MISO 2
#define LCD_MOSI 7
#define LCD_SCLK 6
#define LCD_CS   8
#define LCD_DC   5
#define LCD_WIDTH 320
#define LCD_HEIGHT 480

static esp_lcd_panel_io_handle_t lcd_io = nullptr;

static lv_disp_draw_buf_t draw_buf;
static lv_color_t *draw_buffer = nullptr;
static lv_color_t *draw_buffer_2 = nullptr;
static lv_disp_drv_t disp_drv;
static lv_indev_drv_t indev_drv;
static bool touch_ready = false;
static volatile bool lcd_transfer_done = false;
static lv_obj_t *backlight_label = nullptr;
static lv_obj_t *button_label = nullptr;
static uint32_t button_clicks = 0;

static bool lcd_color_done(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *) {
  lcd_transfer_done = true;
  return false;
}

static bool lcd_command(uint8_t command, const uint8_t *data = nullptr, size_t length = 0) {
  return esp_lcd_panel_io_tx_param(lcd_io, command, data, length) == ESP_OK;
}

static bool lcd_begin() {
  spi_bus_config_t bus_config = {};
  bus_config.sclk_io_num = LCD_SCLK;
  bus_config.mosi_io_num = LCD_MOSI;
  bus_config.miso_io_num = LCD_MISO;
  bus_config.quadwp_io_num = -1;
  bus_config.quadhd_io_num = -1;
  bus_config.max_transfer_sz = LCD_WIDTH * 40 * sizeof(lv_color_t);

  esp_err_t err = spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_CH_AUTO);
  if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
    Serial.printf("ERROR: SPI bus init failed: %s\n", esp_err_to_name(err));
    return false;
  }

  esp_lcd_panel_io_spi_config_t io_config = {};
  io_config.dc_gpio_num = LCD_DC;
  io_config.cs_gpio_num = LCD_CS;
  io_config.pclk_hz = 60000000;
  io_config.spi_mode = 0;
  io_config.trans_queue_depth = 10;
  io_config.on_color_trans_done = lcd_color_done;
  io_config.lcd_cmd_bits = 8;
  io_config.lcd_param_bits = 8;
  err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_config, &lcd_io);
  if (err != ESP_OK) {
    Serial.printf("ERROR: LCD panel IO init failed: %s\n", esp_err_to_name(err));
    return false;
  }

  // This is the exact ST7796 sequence used by the working ESP-IDF BSP.
  lcd_command(0x01); // software reset
  delay(20);
  lcd_command(0x11); // sleep out
  delay(100);
  const uint8_t madctl = 0x48; // BGR + mirror X, same as BSP
  const uint8_t colmod = 0x55; // RGB565
  lcd_command(0x36, &madctl, 1);
  lcd_command(0x3A, &colmod, 1);

  const uint8_t d_f0_c3[] = {0xC3}; lcd_command(0xF0, d_f0_c3, sizeof(d_f0_c3));
  const uint8_t d_f0_96[] = {0x96}; lcd_command(0xF0, d_f0_96, sizeof(d_f0_96));
  const uint8_t d_b4[] = {0x01}; lcd_command(0xB4, d_b4, sizeof(d_b4));
  const uint8_t d_b7[] = {0xC6}; lcd_command(0xB7, d_b7, sizeof(d_b7));
  const uint8_t d_e8[] = {0x40,0x8A,0x00,0x00,0x29,0x19,0xA5,0x33}; lcd_command(0xE8, d_e8, sizeof(d_e8));
  const uint8_t d_c1[] = {0x06}; lcd_command(0xC1, d_c1, sizeof(d_c1));
  const uint8_t d_c2[] = {0xA7}; lcd_command(0xC2, d_c2, sizeof(d_c2));
  const uint8_t d_c5[] = {0x18}; lcd_command(0xC5, d_c5, sizeof(d_c5));
  const uint8_t d_e0[] = {0xF0,0x09,0x0B,0x06,0x04,0x15,0x2F,0x54,0x42,0x3C,0x17,0x14,0x18,0x1B}; lcd_command(0xE0, d_e0, sizeof(d_e0));
  const uint8_t d_e1[] = {0xF0,0x09,0x0B,0x06,0x04,0x03,0x2D,0x43,0x42,0x3B,0x16,0x14,0x17,0x1B}; lcd_command(0xE1, d_e1, sizeof(d_e1));
  const uint8_t d_f0_3c[] = {0x3C}; lcd_command(0xF0, d_f0_3c, sizeof(d_f0_3c));
  const uint8_t d_f0_69[] = {0x69}; lcd_command(0xF0, d_f0_69, sizeof(d_f0_69));
  lcd_command(0x21); // inversion on, same as BSP
  lcd_command(0x29); // display on
  delay(120);
  return true;
}

static bool lcd_send_area(int x1, int y1, int x2, int y2, const void *pixels, size_t bytes) {
  uint8_t column[] = {(uint8_t)(x1 >> 8), (uint8_t)x1, (uint8_t)(x2 >> 8), (uint8_t)x2};
  uint8_t row[] = {(uint8_t)(y1 >> 8), (uint8_t)y1, (uint8_t)(y2 >> 8), (uint8_t)y2};
  if (!lcd_command(0x2A, column, sizeof(column)) || !lcd_command(0x2B, row, sizeof(row))) return false;
  lcd_transfer_done = false;
  if (esp_lcd_panel_io_tx_color(lcd_io, 0x2C, pixels, bytes) != ESP_OK) return false;
  uint32_t started = millis();
  while (!lcd_transfer_done && millis() - started < 1000) delay(1);
  return lcd_transfer_done;
}

static void display_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p) {
  size_t bytes = (area->x2 - area->x1 + 1) * (area->y2 - area->y1 + 1) * sizeof(lv_color_t);
  if (!lcd_send_area(area->x1, area->y1, area->x2, area->y2, color_p, bytes)) {
    Serial.println("ERROR: LVGL LCD transfer failed");
  }
  lv_disp_flush_ready(drv);
}

static void touch_read(lv_indev_drv_t *, lv_indev_data_t *data) {
  static uint16_t last_x = LCD_WIDTH / 2;
  static uint16_t last_y = LCD_HEIGHT / 2;
  static uint32_t failures = 0;
  uint16_t x[2] = {}, y[2] = {};
  uint8_t count = 0;
  const bool read_ok = touch_ready && FT6336_Read(x, y, &count, 1);
  if (touch_ready && !read_ok && (++failures % 200) == 1) {
    Serial.printf("Touch I2C read failed (%lu total)\n", static_cast<unsigned long>(failures));
  }
  if (read_ok && count && x[0] < LCD_WIDTH && y[0] < LCD_HEIGHT) {
    last_x = x[0];
    last_y = y[0];
    data->state = LV_INDEV_STATE_PR;
  } else {
    data->state = LV_INDEV_STATE_REL;
  }
  data->point.x = last_x;
  data->point.y = last_y;
  data->continue_reading = false;
}

#if 0  // Original vendor demo UI and setup; retained for reference.
static void button_event(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_PRESSED) return;
  button_clicks++;
  lv_label_set_text_fmt(button_label, "Clicked: %u", (unsigned)button_clicks);
}

static void slider_event(lv_event_t *event) {
  if (lv_event_get_code(event) != LV_EVENT_VALUE_CHANGED) return;
  int32_t value = lv_slider_get_value(lv_event_get_target(event));
  Board_SetBacklight((uint8_t)value);
  lv_label_set_text_fmt(backlight_label, "Backlight: %d%%", (int)value);
}

static void make_ui() {
  lv_obj_t *screen = lv_scr_act();
  lv_obj_set_style_bg_color(screen, lv_color_hex(0x10233A), 0);
  lv_obj_set_style_bg_grad_color(screen, lv_color_hex(0x24557A), 0);
  lv_obj_set_style_bg_grad_dir(screen, LV_GRAD_DIR_VER, 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *title = lv_label_create(screen);
  lv_label_set_text(title, "ESP32-C5 Touch LCD 3.5");
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);

  lv_obj_t *subtitle = lv_label_create(screen);
  lv_label_set_text(subtitle, "Arduino Core 3.3.10 + LVGL v8");
  lv_obj_set_style_text_color(subtitle, lv_color_hex(0x8DE7F5), 0);
  lv_obj_align(subtitle, LV_ALIGN_TOP_MID, 0, 58);

  lv_obj_t *panel = lv_obj_create(screen);
  lv_obj_set_size(panel, 280, 270);
  lv_obj_align(panel, LV_ALIGN_TOP_MID, 0, 88);
  lv_obj_set_style_radius(panel, 14, 0);
  lv_obj_set_style_border_width(panel, 0, 0);
  lv_obj_set_style_bg_color(panel, lv_color_white(), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *display_status = lv_label_create(panel);
  lv_label_set_text(display_status, "Display: ST7796 320 x 480");
  lv_obj_set_style_text_color(display_status, lv_color_hex(0x18324A), 0);
  lv_obj_align(display_status, LV_ALIGN_TOP_MID, 0, 8);

  lv_obj_t *touch_status = lv_label_create(panel);
  lv_label_set_text(touch_status, "Touch: FT6336 ready");
  lv_obj_set_style_text_color(touch_status, lv_color_hex(0x18324A), 0);
  lv_obj_align(touch_status, LV_ALIGN_TOP_MID, 0, 40);

  lv_obj_t *button = lv_btn_create(panel);
  lv_obj_set_size(button, 180, 58);
  lv_obj_align(button, LV_ALIGN_TOP_MID, 0, 72);
  button_label = lv_label_create(button);
  lv_label_set_text(button_label, "Touch test");
  lv_obj_center(button_label);
  lv_obj_add_event_cb(button, button_event, LV_EVENT_PRESSED, nullptr);

  backlight_label = lv_label_create(panel);
  lv_label_set_text(backlight_label, "Backlight: 100%");
  lv_obj_set_style_text_color(backlight_label, lv_color_hex(0x18324A), 0);
  lv_obj_align(backlight_label, LV_ALIGN_TOP_MID, 0, 155);

  lv_obj_t *slider = lv_slider_create(panel);
  lv_obj_set_size(slider, 220, 18);
  lv_obj_align(slider, LV_ALIGN_TOP_MID, 0, 198);
  lv_slider_set_range(slider, 10, 100);
  lv_slider_set_value(slider, 100, LV_ANIM_OFF);
  lv_obj_add_event_cb(slider, slider_event, LV_EVENT_VALUE_CHANGED, nullptr);

  lv_obj_t *footer = lv_label_create(screen);
  lv_obj_set_width(footer, 290);
  lv_label_set_long_mode(footer, LV_LABEL_LONG_WRAP);
  lv_label_set_text(footer, "LVGL rendering and touch work\nindependently of the SD card");
  lv_obj_set_style_text_color(footer, lv_color_hex(0xD7F6FF), 0);
  lv_obj_set_style_text_align(footer, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(footer, LV_ALIGN_BOTTOM_MID, 0, -24);
  lv_obj_clear_flag(footer, LV_OBJ_FLAG_SCROLLABLE);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("ESP32-C5-Touch-LCD-3.5 ESP-IDF LCD IO + LVGL v8 demo");

  if (!Board_IO_Init(Wire)) {
    Serial.println("ERROR: CH32V003 init failed");
    while (true) delay(1000);
  }
  Board_SetBacklight(0);

  // The working IDF BSP resets touch/LCD before panel initialization.  Do not
  // toggle either expander reset output after ST7796 has been configured.
  touch_ready = FT6336_Init();
  Board_LCD_Reset();

  if (!lcd_begin()) {
    Serial.println("ERROR: IDF-compatible ST7796 init failed");
    while (true) delay(1000);
  }
  constexpr size_t buffer_pixels = LCD_WIDTH * 40;
  draw_buffer = (lv_color_t *)heap_caps_malloc(buffer_pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  draw_buffer_2 = (lv_color_t *)heap_caps_malloc(buffer_pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!draw_buffer || !draw_buffer_2) {
    Serial.println("ERROR: LVGL draw buffer allocation failed");
    while (true) delay(1000);
  }
  Board_SetBacklight(100);

  lv_init();
  lv_disp_draw_buf_init(&draw_buf, draw_buffer, draw_buffer_2, buffer_pixels);
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = LCD_WIDTH;
  disp_drv.ver_res = LCD_HEIGHT;
  disp_drv.flush_cb = display_flush;
  disp_drv.draw_buf = &draw_buf;
  lv_disp_t *display = lv_disp_drv_register(&disp_drv);

  if (touch_ready) {
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = touch_read;
    lv_indev_drv_register(&indev_drv);
  }

  make_ui();
  lv_obj_invalidate(lv_scr_act());
  lv_refr_now(display);
  Serial.println("ESP-IDF LCD IO + LVGL demo started");
}

void loop() {
  lv_tick_inc(5);
  lv_timer_handler();
  delay(5);
}
#endif

namespace {
constexpr uint32_t kUiTaskStackBytes = 8192;
constexpr UBaseType_t kUiTaskPriority = 2;  // above loopTask (1): touch stays live if loop() stalls
constexpr uint32_t kUiPeriodMs = 5;

// Every LVGL call is made with ui_mutex held.  These fields are shared with
// loop() through the public functions below and are also guarded by it.
SemaphoreHandle_t ui_mutex = nullptr;
lv_obj_t *status_label = nullptr;
uint8_t pending_sequence = 0;
bool have_sequence = false;
uint8_t pending_test = 0;
bool have_test = false;
lv_obj_t *main_screen = nullptr;
lv_obj_t *test_screen = nullptr;
lv_obj_t *confirm_overlay = nullptr;
lv_obj_t *test_status_label = nullptr;
bool speed_ramp = true;  // Test screen Speedramp checkbox; checked = gradual Up/Down

using namespace derek_sa;
constexpr uint32_t kBackgroundColor = 0x10233a;
constexpr uint32_t kGreyColor = 0x5b6470;
const char *const kTestNames[] = {"", "UP", "DOWN", "LEFT", "RIGHT", "RED", "GREEN", "BLUE", "WHITE", "OFF"};
static_assert(sizeof(kTestNames) / sizeof(kTestNames[0]) == kTestActionCount, "One name per TestAction");
bool press_needs_draw = false;
uint32_t last_tick_ms = 0;
// RF remote feedback: touchUiFlashSequence() shows a main-screen button in the
// touched colors (via LV_STATE_USER_1, so a real touch is unaffected) and
// ui_task clears it after kFlashMs.
constexpr uint32_t kFlashMs = 400;
lv_obj_t *show_buttons[kSequenceCount] = {};  // indexed by SequenceId
lv_obj_t *flashing_button = nullptr;
uint32_t flash_started_ms = 0;
bool ui_ready = false;

// Touch-down marks the yellow pressed state for an immediate redraw, done by
// ui_task outside LVGL's event processing.  The command is queued on release
// (LV_EVENT_CLICKED) and touchUiPollSequence() withholds it until that redraw
// has happened, so the feedback is always on screen before the command runs.
void pressed_event(lv_event_t *) {
  press_needs_draw = true;
}

void sequence_event(lv_event_t *event) {
  pending_sequence = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  have_sequence = true;
  Serial.printf("Touch: button %u\n", pending_sequence);
}

// --- Test mode: gear -> Yes/No confirmation -> Test screen -> CLOSE ---------
// These run inside lv_timer_handler(), so ui_mutex is already held.
void gear_event(lv_event_t *) {
  lv_obj_clear_flag(confirm_overlay, LV_OBJ_FLAG_HIDDEN);
  lv_obj_move_foreground(confirm_overlay);
}

void confirm_event(lv_event_t *event) {
  const bool yes = lv_event_get_user_data(event) != nullptr;
  lv_obj_add_flag(confirm_overlay, LV_OBJ_FLAG_HIDDEN);
  if (!yes) return;
  lv_label_set_text(test_status_label, "Buttons command ALL clusters");
  lv_scr_load(test_screen);
  Serial.println("Touch: entered Test mode");
}

void close_test_event(lv_event_t *) {
  lv_scr_load(main_screen);
  Serial.println("Touch: left Test mode");
}

void test_event(lv_event_t *event) {
  const uint8_t action = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
  if (action == kTestNone || action >= kTestActionCount) return;
  const bool noRamp = !speed_ramp && (action == kTestUp || action == kTestDown);
  pending_test = action | (noRamp ? kTestFlagNoRamp : 0);
  have_test = true;
  lv_label_set_text_fmt(test_status_label, "Sent: %s%s", kTestNames[action], noRamp ? " (no ramp)" : "");
}

void speed_ramp_event(lv_event_t *event) {
  speed_ramp = lv_obj_has_state(lv_event_get_target(event), LV_STATE_CHECKED);
  Serial.printf("Touch: Speedramp %s\n", speed_ramp ? "on" : "off");
}

// A button with the main screen's look: yellow fill and black text while touched.
lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_coord_t width, lv_coord_t height,
                      uint32_t color, bool darkText, lv_event_cb_t onClick, uintptr_t userData) {
  lv_obj_t *button = lv_btn_create(parent);
  lv_obj_set_size(button, width, height);
  lv_obj_set_style_bg_color(button, lv_color_hex(color), 0);
  lv_obj_set_style_text_color(button, darkText ? lv_color_black() : lv_color_white(), 0);
  lv_obj_set_style_bg_color(button, lv_color_hex(0xffd800), LV_STATE_PRESSED);
  lv_obj_set_style_text_color(button, lv_color_black(), LV_STATE_PRESSED);
  lv_obj_add_event_cb(button, pressed_event, LV_EVENT_PRESSED, nullptr);
  lv_obj_add_event_cb(button, onClick, LV_EVENT_CLICKED, reinterpret_cast<void *>(userData));
  lv_obj_t *label = lv_label_create(button);
  lv_label_set_text(label, text);
  lv_obj_center(label);
  return button;
}

void make_test_ui() {
  // Gear at the top left of the main screen.
  lv_obj_t *gear = make_button(main_screen, LV_SYMBOL_SETTINGS, 44, 34, kGreyColor, false, gear_event, 0);
  lv_obj_align(gear, LV_ALIGN_TOP_LEFT, 6, 3);

  // Modal confirmation: a dimmed full-screen layer that swallows touches to
  // the show buttons underneath, with a Yes/No panel.  Hidden until the gear.
  confirm_overlay = lv_obj_create(main_screen);
  lv_obj_remove_style_all(confirm_overlay);
  lv_obj_set_size(confirm_overlay, LCD_WIDTH, LCD_HEIGHT);
  lv_obj_set_style_bg_color(confirm_overlay, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(confirm_overlay, LV_OPA_70, 0);
  lv_obj_add_flag(confirm_overlay, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_clear_flag(confirm_overlay, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *panel = lv_obj_create(confirm_overlay);
  lv_obj_set_size(panel, 280, 190);
  lv_obj_center(panel);
  lv_obj_set_style_bg_color(panel, lv_color_hex(0x1f3550), 0);
  lv_obj_set_style_border_color(panel, lv_color_hex(0xffd800), 0);
  lv_obj_set_style_border_width(panel, 2, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *question = lv_label_create(panel);
  lv_obj_set_width(question, 240);
  lv_label_set_long_mode(question, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_text_align(question, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(question, lv_color_white(), 0);
  lv_label_set_text(question, "Are you sure you want to enter Test mode?");
  lv_obj_align(question, LV_ALIGN_TOP_MID, 0, 10);
  lv_obj_t *yes = make_button(panel, "Yes", 110, 60, 0x16733c, false, confirm_event, 1);
  lv_obj_align(yes, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_t *no = make_button(panel, "No", 110, 60, kGreyColor, false, confirm_event, 0);
  lv_obj_align(no, LV_ALIGN_BOTTOM_RIGHT, 0, 0);
  lv_obj_add_flag(confirm_overlay, LV_OBJ_FLAG_HIDDEN);

  // The Test screen.
  test_screen = lv_obj_create(nullptr);
  lv_obj_set_style_bg_color(test_screen, lv_color_hex(kBackgroundColor), 0);
  lv_obj_clear_flag(test_screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *title = lv_label_create(test_screen);
  lv_label_set_text(title, LV_SYMBOL_SETTINGS "  TEST MODE");
  lv_obj_set_style_text_color(title, lv_color_hex(0xffd800), 0);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 10, 10);  // left, to leave room for Speedramp

  // Speedramp: checked = Up/Down slew gradually; unchecked = lift moves at once.
  lv_obj_t *ramp = lv_checkbox_create(test_screen);
  lv_checkbox_set_text(ramp, "Speedramp");
  lv_obj_set_style_text_color(ramp, lv_color_white(), 0);
  lv_obj_add_state(ramp, LV_STATE_CHECKED);
  lv_obj_set_ext_click_area(ramp, 8);
  lv_obj_add_event_cb(ramp, speed_ramp_event, LV_EVENT_VALUE_CHANGED, nullptr);
  lv_obj_align(ramp, LV_ALIGN_TOP_RIGHT, -8, 6);
  speed_ramp = true;
  test_status_label = lv_label_create(test_screen);
  lv_obj_set_style_text_color(test_status_label, lv_color_hex(0xbfe8f0), 0);
  lv_obj_align(test_status_label, LV_ALIGN_TOP_MID, 0, 32);
  lv_label_set_text(test_status_label, "");

  // Four-way pad.  Up/Down raise and lower every Derek; Left/Right pan them.
  constexpr uint32_t kPadColor = 0x2f5f8a;
  lv_obj_t *up = make_button(test_screen, LV_SYMBOL_UP "  UP", 100, 62, kPadColor, false, test_event, kTestUp);
  lv_obj_align(up, LV_ALIGN_TOP_MID, 0, 58);
  lv_obj_t *left = make_button(test_screen, LV_SYMBOL_LEFT "  LEFT", 100, 62, kPadColor, false, test_event, kTestLeft);
  lv_obj_align(left, LV_ALIGN_TOP_MID, -106, 126);
  lv_obj_t *right = make_button(test_screen, "RIGHT  " LV_SYMBOL_RIGHT, 100, 62, kPadColor, false, test_event, kTestRight);
  lv_obj_align(right, LV_ALIGN_TOP_MID, 106, 126);
  lv_obj_t *down = make_button(test_screen, LV_SYMBOL_DOWN "  DOWN", 100, 62, kPadColor, false, test_event, kTestDown);
  lv_obj_align(down, LV_ALIGN_TOP_MID, 0, 194);

  // Color buttons set every LED (spotlights and both eyes) on every Derek.
  lv_obj_t *red = make_button(test_screen, "RED", 96, 56, 0xc62828, false, test_event, kTestRed);
  lv_obj_align(red, LV_ALIGN_TOP_MID, -102, 272);
  lv_obj_t *green = make_button(test_screen, "GREEN", 96, 56, 0x2e7d32, false, test_event, kTestGreen);
  lv_obj_align(green, LV_ALIGN_TOP_MID, 0, 272);
  lv_obj_t *blue = make_button(test_screen, "BLUE", 96, 56, 0x1565c0, false, test_event, kTestBlue);
  lv_obj_align(blue, LV_ALIGN_TOP_MID, 102, 272);
  lv_obj_t *white = make_button(test_screen, "WHITE", 147, 56, 0xf0f0f0, true, test_event, kTestWhite);
  lv_obj_align(white, LV_ALIGN_TOP_MID, -76, 336);
  lv_obj_t *off = make_button(test_screen, "OFF", 147, 56, 0x202020, false, test_event, kTestOff);
  lv_obj_align(off, LV_ALIGN_TOP_MID, 76, 336);

  lv_obj_t *close = make_button(test_screen, LV_SYMBOL_CLOSE "  CLOSE", 296, 62, kGreyColor, false, close_test_event, 0);
  lv_obj_align(close, LV_ALIGN_TOP_MID, 0, 406);
}

void ui_task(void *) {
  for (;;) {
    if (xSemaphoreTake(ui_mutex, portMAX_DELAY) == pdTRUE) {
      const uint32_t now = millis();
      lv_tick_inc(now - last_tick_ms); last_tick_ms = now;
      if (flashing_button && now - flash_started_ms >= kFlashMs) {
        lv_obj_clear_state(flashing_button, LV_STATE_USER_1);
        flashing_button = nullptr;
      }
      lv_timer_handler();
      if (press_needs_draw) { lv_refr_now(nullptr); press_needs_draw = false; }
      xSemaphoreGive(ui_mutex);
    }
    vTaskDelay(pdMS_TO_TICKS(kUiPeriodMs));
  }
}

void make_show_ui(const char *firmwareVersion) {
  lv_obj_t *screen = lv_scr_act();
  main_screen = screen;
  lv_obj_set_style_bg_color(screen, lv_color_hex(kBackgroundColor), 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_t *title = lv_label_create(screen);
  lv_label_set_text(title, "DEREK  |  RED KETTLE");
  lv_obj_set_style_text_color(title, lv_color_white(), 0);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 12);
  lv_obj_t *version = lv_label_create(screen);
  lv_label_set_text(version, firmwareVersion);
  lv_obj_set_style_text_color(version, lv_color_hex(0xffd800), 0);
  lv_obj_align(version, LV_ALIGN_TOP_RIGHT, -8, 12);
  status_label = lv_label_create(screen);
  lv_obj_set_width(status_label, 296);
  lv_label_set_long_mode(status_label, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_color(status_label, lv_color_hex(0xbfe8f0), 0);
  lv_obj_set_style_text_align(status_label, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(status_label, LV_ALIGN_TOP_MID, 0, 39);
  lv_label_set_text(status_label, "At rest | Clusters: 0");
  static const char *const labels[] = {
    "Merry Christmas!", "Going Shopping", "Thank you for your donation!", "Look, it's Santa's Helper!", "REST / HIDE"
  };
  static const uint8_t ids[] = {1, 2, 3, 4, 0};
  for (uint8_t i = 0; i < 5; ++i) {
    lv_obj_t *button = lv_btn_create(screen);
    lv_obj_set_size(button, 286, 68);
    lv_obj_align(button, LV_ALIGN_TOP_MID, 0, 72 + i * 78);
    const lv_color_t color = lv_color_hex(i == 4 ? 0x5b6470 : (i % 2 ? 0x16733c : 0x9a222b));
    lv_obj_set_style_bg_color(button, color, 0);
    lv_obj_set_style_text_color(button, lv_color_white(), 0);
    // While touched: yellow fill, black text (the label inherits it).
    lv_obj_set_style_bg_color(button, lv_color_hex(0xffd800), LV_STATE_PRESSED);
    lv_obj_set_style_text_color(button, lv_color_black(), LV_STATE_PRESSED);
    // The same look while flashed for an RF remote press.
    lv_obj_set_style_bg_color(button, lv_color_hex(0xffd800), LV_STATE_USER_1);
    lv_obj_set_style_text_color(button, lv_color_black(), LV_STATE_USER_1);
    show_buttons[ids[i]] = button;
    lv_obj_add_event_cb(button, pressed_event, LV_EVENT_PRESSED, nullptr);
    lv_obj_add_event_cb(button, sequence_event, LV_EVENT_CLICKED, reinterpret_cast<void *>(static_cast<uintptr_t>(ids[i])));
    lv_obj_t *label = lv_label_create(button);
    lv_obj_set_width(label, 260);
    lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(label, labels[i]);
    lv_obj_center(label);
  }
  make_test_ui();  // last, so the confirmation overlay sits above the show buttons
}
}  // namespace

bool touchUiBegin(const char *firmwareVersion) {
  if (!Board_IO_Init(Wire)) { Serial.println("Display I/O expander unavailable"); return false; }
  Board_SetBacklight(0);
  touch_ready = FT6336_Init();
  Board_LCD_Reset();
  if (!lcd_begin()) return false;
  constexpr size_t pixels = LCD_WIDTH * 40;
  draw_buffer = static_cast<lv_color_t *>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  draw_buffer_2 = static_cast<lv_color_t *>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
  if (!draw_buffer || !draw_buffer_2) { Serial.println("Display buffer allocation failed"); return false; }
  lv_init();
  lv_disp_draw_buf_init(&draw_buf, draw_buffer, draw_buffer_2, pixels);
  lv_disp_drv_init(&disp_drv);
  disp_drv.hor_res = LCD_WIDTH; disp_drv.ver_res = LCD_HEIGHT;
  disp_drv.flush_cb = display_flush; disp_drv.draw_buf = &draw_buf;
  if (!lv_disp_drv_register(&disp_drv)) return false;
  if (touch_ready) {
    lv_indev_drv_init(&indev_drv); indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = touch_read; lv_indev_drv_register(&indev_drv);
  }
  make_show_ui(firmwareVersion);
  Board_SetBacklight(100);
  ui_mutex = xSemaphoreCreateMutex();
  if (!ui_mutex) { Serial.println("UI mutex allocation failed"); return false; }
  last_tick_ms = millis();
  if (xTaskCreate(ui_task, "derek-ui", kUiTaskStackBytes, nullptr, kUiTaskPriority, nullptr) != pdPASS) {
    Serial.println("UI task creation failed"); return false;
  }
  ui_ready = true;
  return touch_ready;
}

bool touchUiPollSequence(uint8_t &sequence) {
  if (!ui_ready || xSemaphoreTake(ui_mutex, 0) != pdTRUE) return false;
  const bool ready = have_sequence && !press_needs_draw;
  if (ready) { sequence = pending_sequence; have_sequence = false; }
  xSemaphoreGive(ui_mutex);
  return ready;
}

bool touchUiPollTest(uint8_t &action) {
  if (!ui_ready || xSemaphoreTake(ui_mutex, 0) != pdTRUE) return false;
  const bool ready = have_test && !press_needs_draw;
  if (ready) { action = pending_test; have_test = false; }
  xSemaphoreGive(ui_mutex);
  return ready;
}

void touchUiFlashSequence(uint8_t sequence) {
  if (!ui_ready || sequence >= kSequenceCount || !show_buttons[sequence]) return;
  // Skip rather than stall the RF poll if the UI is busy drawing.
  if (xSemaphoreTake(ui_mutex, pdMS_TO_TICKS(20)) != pdTRUE) return;
  if (flashing_button && flashing_button != show_buttons[sequence]) lv_obj_clear_state(flashing_button, LV_STATE_USER_1);
  flashing_button = show_buttons[sequence];
  lv_obj_add_state(flashing_button, LV_STATE_USER_1);
  flash_started_ms = millis();
  xSemaphoreGive(ui_mutex);
}

void touchUiStatus(const char *name, uint8_t online, bool radioReady) {
  // Skip this update rather than wait if the UI is busy; the next one follows in 1 s.
  if (!ui_ready || xSemaphoreTake(ui_mutex, pdMS_TO_TICKS(20)) != pdTRUE) return;
  lv_label_set_text_fmt(status_label, "%s | Clusters: %u%s", name, online, radioReady ? "" : " | Radio error");
  xSemaphoreGive(ui_mutex);
}
