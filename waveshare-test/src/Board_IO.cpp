// Adapted from derek-mcu-sa/src/Board_IO.cpp and Waveshare's 01_exio example
// (Apache-2.0, see WAVESHARE-LICENSE.txt), widened to the 16-pin registers.
#include "Board_IO.h"

static TwoWire *io_wire = &Wire;
static constexpr uint16_t kBoardOutputMask =
    (1U << BOARD_TP_RST_EXIO) | (1U << BOARD_LCD_RST_EXIO) | (1U << BOARD_POWER_EXIO);
static uint16_t io_mode = kBoardOutputMask;
static uint16_t io_output = 0;
static bool io_ready = false;

static bool write_u8(uint8_t reg, uint8_t value) {
  io_wire->beginTransmission(BOARD_IO_EXTENSION_ADDR);
  io_wire->write(reg);
  io_wire->write(value);
  return io_wire->endTransmission() == 0;
}
static bool write_u16(uint8_t reg, uint16_t value) {
  io_wire->beginTransmission(BOARD_IO_EXTENSION_ADDR);
  io_wire->write(reg);
  io_wire->write(static_cast<uint8_t>(value & 0xFF));  // EXIO0-7
  io_wire->write(static_cast<uint8_t>(value >> 8));    // EXIO8-15
  return io_wire->endTransmission() == 0;
}
static bool read_u16(uint8_t reg, uint16_t &value) {
  io_wire->beginTransmission(BOARD_IO_EXTENSION_ADDR);
  io_wire->write(reg);
  if (io_wire->endTransmission(false) != 0) return false;
  if (io_wire->requestFrom(BOARD_IO_EXTENSION_ADDR, 2) != 2) return false;
  const uint8_t low = io_wire->read();
  value = static_cast<uint16_t>(low | (io_wire->read() << 8));
  return true;
}

bool Board_IO_Init(TwoWire &wire) {
  io_wire = &wire;
  io_wire->begin(BOARD_I2C_SDA_PIN, BOARD_I2C_SCL_PIN);
  io_wire->setClock(BOARD_I2C_FREQ_HZ);
  // Board pins are outputs; E8-E15 start as inputs.  Same reset pulse as the
  // working derek-mcu-sa init.
  io_mode = kBoardOutputMask;
  io_ready = write_u16(BOARD_IO_EXTENSION_MODE_REG, io_mode) &&
             write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, 0) &&
             write_u8(BOARD_IO_EXTENSION_PWM_REG, 0);
  if (!io_ready) return false;
  io_output = (1U << BOARD_TP_RST_EXIO) | (1U << BOARD_LCD_RST_EXIO);
  io_ready = write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  delay(50);
  io_output = 0;
  io_ready = io_ready && write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  delay(50);
  io_output = kBoardOutputMask;
  io_ready = io_ready && write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
  return io_ready;
}

bool Board_IO_SetHeaderMode(uint8_t pin, bool output) {
  if (!io_ready || pin < BOARD_FIRST_HEADER_EXIO || pin > 15) return false;
  if (output) io_mode |= (1U << pin); else io_mode &= ~(1U << pin);
  io_mode |= kBoardOutputMask;
  return write_u16(BOARD_IO_EXTENSION_MODE_REG, io_mode);
}
bool Board_IO_SetOutput(uint8_t pin, bool level) {
  if (!io_ready || pin > 15) return false;
  if (level) io_output |= (1U << pin); else io_output &= ~(1U << pin);
  return write_u16(BOARD_IO_EXTENSION_OUTPUT_REG, io_output);
}
bool Board_IO_ReadInputs(uint16_t &bits) {
  return io_ready && read_u16(BOARD_IO_EXTENSION_INPUT_REG, bits);
}
bool Board_IO_ReadAdc(uint16_t &value) {
  return io_ready && read_u16(BOARD_IO_EXTENSION_ADC_REG, value);
}
bool Board_SetBacklight(uint8_t percent) {
  if (!io_ready) return false;
  if (percent > 100) percent = 100;
  return write_u8(BOARD_IO_EXTENSION_PWM_REG, static_cast<uint8_t>(percent * 255U / 100U));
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
