# Derek MCU SA

**Test mode:** the gear at the top left asks "Are you sure you want to enter Test mode?". Yes opens the Test screen; No returns to the main screen. On the Test screen, UP/DOWN/LEFT/RIGHT raise, lower or pan every Derek on every cluster, and RED/GREEN/BLUE/WHITE/OFF set all of their LEDs. Each press broadcasts one `kPacketTest` command. CLOSE returns to the main screen without sending anything, so the Dereks keep the last test pose until a show or REST / HIDE is chosen.

Standalone master controller for the Waveshare ESP32-C5-Touch-LCD-3.5-C-EN. The display offers four show buttons, Rest / Hide, the selected show, the number of recently reporting clusters, and radio initialization status. The camera is not initialized or used.

The C5 sketch profile uses Waveshare's documented Arduino ESP32 core 3.3.12, ESP32C5 Dev Module, USB CDC and PSRAM enabled, QIO, 16 MB flash and the 3 MB app / 9.9 MB FATFS partition. It requires LVGL 8.4.0. Arduino CLI users can compile with `arduino-cli compile --profile waveshare-c5-sa derek-mcu-sa`. Arduino IDE users should select the same board settings and install LVGL 8.4.0. `lv_conf.h` is the configuration from Waveshare's `07_lvgl_demo`.

The display and touch driver in `src/` is adapted from [Waveshare's Arduino example](https://github.com/waveshareteam/ESP32-C5-Touch-LCD-3.5/tree/main/examples/arduino/examples/07_lvgl_demo); see `src/WAVESHARE-LICENSE.txt`. It uses the board's I/O expander and shared I2C bus to initialize the ST7796 and FT6336. Failure to initialize the screen or touch is logged; serial, radio and RF processing continue.

`lv_conf.h` deviates from Waveshare's in one way: `LV_MEM_SIZE` is 48 KB instead of 128 KB. LVGL's pool is static internal RAM, and at 128 KB only ~49 KB of internal heap remained, so `WiFi.mode()` failed and ESP-NOW never started. With 48 KB, ~131 KB is free before the radio starts (logged at boot).

RF receiver A through D request Merry Christmas, Going Shopping, Thank You for Your Donation, and Santa's Helper. The RX480E outputs are active-high and must be powered at a safe 3.3 V.

| RX480E | 32-pin header | Expander input | Fob / show |
|---|---|---|---|
| VCC | 31 (3V3) | — | — |
| GND | 29 (G) | — | — |
| D0 | 6 (E8) | EXIO8 | D: Santa's Helper |
| D1 | 8 (E9) | EXIO9 | C: Thank You |
| D2 | 10 (E10) | EXIO10 | B: Going Shopping |
| D3 | 12 (E11) | EXIO11 | A: Merry Christmas |

The receiver is read through the board's CH32V006 I/O expander (I2C 0x24), not ESP32 GPIOs: the header's direct GPIOs (0, 1, 9, TX/RX) did not register input on this board. The expander runs Waveshare's 16-pin firmware, so its mode, output and input registers are 16-bit (EXIO0–7 then EXIO8–15); EXIO8–15 are left as inputs. Inputs are polled with PWR every 20 ms, and a rising edge starts the show (125 ms debounce) and flashes that show's on-screen button yellow for 0.4 s, as a touch would. The installed fob's letters run opposite the receiver outputs (D3 = A … D0 = D, as found on the Halloween MCU), so `kRemoteButtonExio` is `{11, 10, 9, 8}` for A–D; if a replacement fob maps differently, reorder it. Each input change is logged as `RF A (E11) -> HIGH`. Set an entry to `-1` to disable that input. Keep the receiver on 3.3 V: the expander's inputs are not 5 V tolerant. The ESP32-C5's GPIO 15–22 are the flash/PSRAM bus and must never be used. The serial monitor accepts `1`–`4` and `0`/`R` for rest.

BOOT (GPIO28, active-low) and PWR (expander EXIO6, active-high) have debounced hooks in `onBootButtonPressed()` and `onPowerButtonPressed()`; they currently log events and do not trigger shows. PWR retains the hardware power behavior and a long press may power the unit down. RESET is a hardware reset, not an application button; startup logs the reset reason. BOOT also participates in download mode when held at reset.

ESP-NOW runs on the fixed 2.4 GHz channel `kEspNowChannel` (1) in `src/SAProtocol.h`; the MCU also forces 2.4 GHz-only band mode because the C5 is dual-band and the S3 clusters are not. Change the channel in both copies of `SAProtocol.h` together. A failed radio start logs the step that failed. The screen shows received cluster reports; it does not guarantee delivery of a broadcast command or synchronized playback.
