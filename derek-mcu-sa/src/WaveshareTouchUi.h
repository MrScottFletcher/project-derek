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
// Briefly shows a main-screen show button (a derek_sa::SequenceId) in its
// touched colors, as feedback for an RF remote press.
void touchUiFlashSequence(uint8_t sequence);
void touchUiStatus(const char *sequenceName, uint8_t online, bool radioReady);
