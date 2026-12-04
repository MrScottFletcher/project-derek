#pragma once
#include <Arduino.h>

#define LCD_WIDTH 320
#define LCD_HEIGHT 480

// Initializes the I/O expander, ST7796 LCD, FT6336 touch and LVGL.  After it
// returns true, call displayService() from loop() to drive LVGL.
bool displayBegin();
bool displayTouchReady();
void displayService();
