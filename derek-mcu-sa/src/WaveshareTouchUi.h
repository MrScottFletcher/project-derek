#pragma once
#include <Arduino.h>

// The UI runs in its own FreeRTOS task once touchUiBegin() succeeds, so the
// display keeps drawing and taking touches even if loop() is slow or blocked.
// The other functions are safe to call from loop().
bool touchUiBegin(const char *firmwareVersion);
bool touchUiPollSequence(uint8_t &sequence);
// Returns a derek_sa::TestAction pressed on the Test screen, once per press.
// Up/Down carry derek_sa::kTestFlagNoRamp when the Speedramp box is unchecked.
bool touchUiPollTest(uint8_t &action);
void touchUiStatus(const char *sequenceName, uint8_t online, bool radioReady);
