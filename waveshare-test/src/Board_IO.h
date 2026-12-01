#pragma once
#include <Arduino.h>
#include <Wire.h>

// Waveshare ESP32-C5-Touch-LCD-3.5 board I2C bus and CH32V006 I/O expander.
// The expander exposes 16 pins (EXIO0-15) through 16-bit little-endian
// registers: [reg, EXIO0-7, EXIO8-15].  Mode bit 1 = output.  This matches
// Waveshare's 01_exio Arduino example for this board.
#define BOARD_I2C_SDA_PIN 27
#define BOARD_I2C_SCL_PIN 26
#define BOARD_I2C_FREQ_HZ 400000
#define BOARD_IO_EXTENSION_ADDR 0x24
#define BOARD_IO_EXTENSION_MODE_REG 0x02
#define BOARD_IO_EXTENSION_OUTPUT_REG 0x03
#define BOARD_IO_EXTENSION_INPUT_REG 0x04
#define BOARD_IO_EXTENSION_PWM_REG 0x05
#define BOARD_IO_EXTENSION_ADC_REG 0x06

// Board-internal expander pins.  These are always outputs and are never
// changed by the test UI.
#define BOARD_TP_RST_EXIO 0
#define BOARD_LCD_RST_EXIO 1
#define BOARD_POWER_EXIO 5
#define BOARD_PWR_BUTTON_EXIO 6  // input, high while PWR is pressed
#define BOARD_FIRST_HEADER_EXIO 8  // E8-E15 are on the back header

bool Board_IO_Init(TwoWire &wire = Wire);
// Header pins E8-E15 only; board-internal pins are refused.
bool Board_IO_SetHeaderMode(uint8_t pin, bool output);
bool Board_IO_SetOutput(uint8_t pin, bool level);
bool Board_IO_ReadInputs(uint16_t &bits);
bool Board_IO_ReadAdc(uint16_t &value);
bool Board_SetBacklight(uint8_t percent);
void Board_LCD_Reset(void);
void Board_Touch_Reset(void);
