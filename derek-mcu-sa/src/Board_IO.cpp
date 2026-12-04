#include "Board_IO.h"

static TwoWire *io_wire = &Wire;
static uint16_t io_output = 0;
static bool io_ready = false;

static bool write_reg(uint8_t reg, const uint8_t *data, size_t len) {
  io_wire->beginTransmission(BOARD_IO_EXTENSION_ADDR);
  io_wire->write(reg);
  io_wire->write(data, len);
  return io_wire->endTransmission() == 0;
}
// The board's CH32V006 runs Waveshare's 16-pin firmware: the mode and output
// registers take EXIO0-7 then EXIO8-15, as in Waveshare's io_extension.cpp.
static bool write_u16(uint8_t reg, uint16_t value) {
  const uint8_t data[2] = {static_cast<uint8_t>(value & 0xFF), static_cast<uint8_t>(value >> 8)};
  return write_reg(reg, data, sizeof(data));
}
bool Board_IO_Init(TwoWire &wire) {
  io_wire = &wire;
  io_wire->begin(BOARD_I2C_SDA_PIN, BOARD_I2C_SCL_PIN);
  io_wire->setClock(BOARD_I2C_FREQ_HZ);
  // Direction bit 1 means output.  Only the reset/power lines are outputs;
  // every other EXIO, including EXIO8-15 on the header, stays an input.
  const uint8_t pwm = 0;
  io_ready = write_u16(BOARD_IO_EXTENSION_MODE_REG, 0x00FF) &&
             write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, 0x0000) &&
             write_reg(BOARD_IO_EXTENSION_PWM_REG, &pwm, 1) &&
             write_u16(BOARD_IO_EXTENSION_MODE_REG,
                       (1U << BOARD_TP_RST_EXIO) |
                       (1U << BOARD_LCD_RST_EXIO) |
                       (1U << BOARD_POWER_EXIO));
  if (!io_ready) return false;

  io_output = (1U << BOARD_TP_RST_EXIO) | (1U << BOARD_LCD_RST_EXIO);
  io_ready = write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  delay(50);
  io_output = 0;
  io_ready = io_ready && write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  delay(50);
  io_output = (1U << BOARD_TP_RST_EXIO) |
              (1U << BOARD_LCD_RST_EXIO) |
              (1U << BOARD_POWER_EXIO);
  io_ready = io_ready && write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  return io_ready;
}
bool Board_IO_SetOutput(uint8_t pin, bool level) {
  if (pin > 15 || (!io_ready && !Board_IO_Init(*io_wire))) return false;
  if (level) io_output |= (1U << pin); else io_output &= ~(1U << pin);
  return write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
}
bool Board_SetBacklight(uint8_t percent) {
  if (!io_ready && !Board_IO_Init(*io_wire)) return false;
  if (percent > 100) percent = 100;
  uint8_t pwm = (uint8_t)(percent * 255U / 100U);
  return write_reg(BOARD_IO_EXTENSION_PWM_REG, &pwm, 1);
}
void Board_LCD_Reset(void) {
  Board_IO_SetOutput(BOARD_LCD_RST_EXIO, true); delay(10);
  Board_IO_SetOutput(BOARD_LCD_RST_EXIO, false); delay(20);
  Board_IO_SetOutput(BOARD_LCD_RST_EXIO, true); delay(120);
}
void Board_Touch_Reset(void) {
  Board_IO_SetOutput(BOARD_TP_RST_EXIO, true); delay(10);
  Board_IO_SetOutput(BOARD_TP_RST_EXIO, false); delay(20);
  Board_IO_SetOutput(BOARD_TP_RST_EXIO, true); delay(120);
}
// One read of the 16-bit input register: bit n is EXIOn's level.
static uint32_t read_failures = 0;
uint32_t Board_IO_ReadFailures() { return read_failures; }
bool Board_ReadInputs(uint16_t &levels) {
  if (!io_ready) { ++read_failures; return false; }
  io_wire->beginTransmission(BOARD_IO_EXTENSION_ADDR);
  io_wire->write(BOARD_IO_EXTENSION_INPUT_REG);
  // A full STOP before the read; with a repeated start the expander dropped
  // reads in multi-second bursts.
  if (io_wire->endTransmission(true) != 0 || io_wire->requestFrom(BOARD_IO_EXTENSION_ADDR, 2) != 2) { ++read_failures; return false; }
  const uint8_t low = io_wire->read();
  levels = static_cast<uint16_t>(low | (static_cast<uint16_t>(io_wire->read()) << 8));
  return true;
}
