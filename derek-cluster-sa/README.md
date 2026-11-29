# Derek Cluster SA

Standalone cluster firmware for the Salvation Army Red Kettle display. This is a new application; `derek-cluster` remains the Halloween/QLC+ version.

It retains the original cluster hardware mappings: PCA9685 servo channels, LED-chain order, DFPlayer serial connections, cluster DIP inputs, and PIR inputs. Its ESP-NOW packets use magic `0x5341` and are intentionally incompatible with the Halloween protocol.

## Sequence format

The sequence library is in `derek-cluster-sa.ino`. Each definition has two DFPlayer track numbers and an array of timed steps. Every step supplies pan, lift, spotlight, right-eye, and left-eye values for all eight Dereks. Playback loops after the final step. A new `PlaySequence` command interrupts immediately, begins its two audio cues, and applies its first pose; `Rest` immediately lowers/centers/blackouts every Derek.

Raises are staggered within a cluster: when several Dereks are told to raise at once, each starts `kLiftRaiseStaggerMs` (20 ms) after the previous one, in Derek order. This applies to sequences and to Test Up. Lowering is never delayed. Set it to 0 to raise all together.

Test Up/Down honor the MCU Test screen's Speedramp checkbox. Checked (the default), the lift moves at the normal ramped slew. Unchecked, the MCU sets `kTestFlagNoRamp` in the test byte and the lift jumps to its target in one update. Sequences always ramp.

Servo output matches the Halloween `derek-cluster` on the same hardware. Both axes map 0–180° to 500–2500 µs (lift is clamped to 170°). A channel is written only when its pulse changes, and then until the PCA9685 has acknowledged it `kServoRefreshPasses` (3) times. Writes go out in batches: every `kServoServiceIntervalMs` (5 ms), the next `kServoDereksPerService` (2) Dereks that owe writes, in round-robin order. That's at most 4 I2C writes at once, and all 8 Dereks are serviced every 20 ms. Raise the interval to space writes further apart. Once every servo has been at its target for `kServoSoftRestDelayMs` (1 s), the PCA9685 outputs are disabled through OE, so idle servos stop holding against the lid. The next movement re-enables them. Failed writes are counted per channel and retried, and the serial log prints them at most once per second as `PCA9685 write failures (channel:count): ...`.

Initial placeholders use DFPlayer tracks 1/2, 3/4, 5/6, and 7/8. Put matching zero-padded MP3 files in each player's `/mp3` directory before expecting audible cues.

## Test commands

`kPacketTest` (kind 5) carries a `TestAction` in the `sequenceId` byte. It stops any running sequence (audio already playing is not stopped) and changes one thing on all eight Dereks: lift to `kTestLiftUp`/`kTestLiftDown`, pan to `kTestPanLeft`/`kTestPanRight`, or every LED to red, green, blue, white or off. Servos slew there at the normal rate. A cluster built before this change ignores the packet.

## Radio and health

ESP-NOW runs on the fixed 2.4 GHz channel `kEspNowChannel` (1) in `src/SAProtocol.h`, which must match the MCU's copy. Status `healthFlags`: bit 0 PCA9685 answered on I2C, bit 1 DFPlayer 1 answered a volume query, bit 2 DFPlayer 2 answered. If the PCA9685 is absent, servo writes are skipped and LEDs, audio and radio continue. A DFPlayer that misses the boot-time probe (it may still be starting) is still sent play commands.

## Arduino dependencies

`sketch.yaml` pins the build: board `esp32:esp32:fri3d_2024_esp32s3` (the board selection `derek-cluster` uses), ESP32 core 3.3.12 (the MCU's core), Adafruit NeoPixel 1.15.5, Adafruit PWM Servo Driver Library 3.0.3, Adafruit BusIO 1.17.4, DFPlayerMini_Fast 1.2.4 and FireTimer 1.0.5. Compile with `arduino-cli compile --profile cluster-s3 derek-cluster-sa`, adding `-p <port> --upload` to flash.
