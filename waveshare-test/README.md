# Waveshare ESP32-C5 3.5" header pin tester

Standalone test app for the Waveshare ESP32-C5-Touch-LCD-3.5 (the board used by `derek-mcu-sa`). It is not part of the Derek firmware.

Every testable pin on the back header gets a tile showing its level. The tile is green for HIGH, slate for LOW and red for a read error. When a level changes, the tile flashes yellow and its `xN` change counter goes up. Tap a tile to cycle its mode:

- GPIO: `IN PU` → `IN PD` → `OUT L` → `OUT H`
- E8–E15: `IN` → `OUT L` → `OUT H`

Output tiles have an orange border. Every change is also logged to the USB serial monitor at 115200 baud.

## Build

Same board settings as `derek-mcu-sa`: core esp32 3.3.12, ESP32C5 Dev Module, USB CDC, PSRAM, LVGL 8.4.0.

```
arduino-cli compile --profile waveshare-c5-test waveshare-test
arduino-cli compile --profile waveshare-c5-test waveshare-test -p COM4 --upload
```

## Pins

| Header label | Source | Notes |
|---|---|---|
| 0, 1, 9 | GPIO0, GPIO1, GPIO9 | default input with pull-up |
| TX, RX | GPIO11, GPIO12 | UART0; free because Serial is USB CDC |
| 28 | GPIO28 (BOOT) | read-only; LOW while BOOT is pressed |
| E8–E15 | CH32V006 expander 0x24, EXIO8–15 | default input; the expander has no pull-ups, so unconnected pins may float |
| PWR | expander EXIO6 | read-only; HIGH while PWR is pressed |
| ADC | unknown | see below |
| SCL, SDA | GPIO26, GPIO27 | board I2C bus (display, touch, expander); not toggled. The footer lists the I2C addresses found |
| RST | chip reset | not readable; the footer shows the last reset reason (`RST pin` after pressing it) |
| SWD, NC | — | not testable from the ESP32 |

Waveshare does not say which pin "ADC" reaches. The third group shows the expander's ADC register (`ADC exp`, raw value) and the unused GPIOs 4, 10, 23, 24 and 25. Jumper ADC to G and then to 3V3, and see which tile follows.

The expander is driven with 16-bit little-endian registers (mode `0x02`, output `0x03`, input `0x04`, PWM `0x05`, ADC `0x06`, mode bit 1 = output). This follows Waveshare's `01_exio` example for this board. EXIO0, 1 and 5 (touch reset, LCD reset, power) stay outputs and are never changed.
