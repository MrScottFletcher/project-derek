#pragma once
#include <Arduino.h>
#include <Wire.h>

#define BOARD_I2C_SDA_PIN 27
#define BOARD_I2C_SCL_PIN 26
// 100 kHz as in Waveshare's IDF io_extension driver: the CH32V006 acknowledges
// writes at 400 kHz but returns no data on reads.  Touch shares this bus.
#define BOARD_I2C_FREQ_HZ 100000
#define BOARD_IO_EXTENSION_ADDR 0x24
#define BOARD_IO_EXTENSION_MODE_REG 0x02
#define BOARD_IO_EXTENSION_OUTPUT_REG 0x03
#define BOARD_IO_EXTENSION_INPUT_REG 0x04
#define BOARD_IO_EXTENSION_PWM_REG 0x05
#define BOARD_TP_RST_EXIO 0
#define BOARD_LCD_RST_EXIO 1
#define BOARD_POWER_EXIO 5
#define BOARD_PWR_KEY_EXIO 6  // input: high while PWR is pressed

bool Board_IO_Init(TwoWire &wire = Wire);
bool Board_IO_SetOutput(uint8_t pin, bool level);
bool Board_SetBacklight(uint8_t percent);
void Board_LCD_Reset(void);
void Board_Touch_Reset(void);
// Reads all 16 EXIO levels (bit n = EXIOn).  False if the expander did not
// answer or was never initialized; levels is then unchanged.
bool Board_ReadInputs(uint16_t &levels);
uint32_t Board_IO_ReadFailures();  // failed Board_ReadInputs() calls since boot
