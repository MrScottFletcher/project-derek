# Derek Cluster SA

Standalone cluster firmware for the Salvation Army Red Kettle display. This is a new application; `derek-cluster` remains the Halloween/QLC+ version.

It retains the original cluster hardware mappings: PCA9685 servo channels, LED-chain order, DFPlayer serial connections, cluster DIP inputs, and PIR inputs. Its ESP-NOW packets use magic `0x5341` and are intentionally incompatible with the Halloween protocol.

## Sequence format

The sequence library is in `derek-cluster-sa.ino`. Each definition has its first audio track number and an array of timed steps. Every step supplies pan, lift, spotlight, right-eye, and left-eye values for all eight Dereks. The table is shared choreography, not a lockstep script: each Derek plays it on its own clock, with the variations described below. Steps loop until the show has run `kSequenceDurationMs` (20 s); then every Derek rests. A new `PlaySequence` command interrupts immediately and starts its audio, and each Derek starts the first step within `kDerekStartSpreadMs`. `Rest` immediately lowers, centers and blacks out every Derek and stops both DFPlayers.

### Audio

Each show has its own number of 20-second audio versions (`audioVersions` in `kSequences`). Each play of a show on a cluster uses its next version, wrapping back to 1 after the last, counted separately per show; after a reboot every show starts again at version 1. Both DFPlayers on a cluster play the same track, selected by file name from the card's `MP3` folder:

| Show | Versions | Files |
| --- | ---: | --- |
| 1 Merry Christmas | 4 | `MP3/0001.mp3`–`MP3/0004.mp3` |
| 2 Going Shopping | 3 | `MP3/0005.mp3`–`MP3/0007.mp3` |
| 3 Thank You for Your Donation | 2 | `MP3/0008.mp3`–`MP3/0009.mp3` |
| 4 Santa's Helper | 2 | `MP3/0010.mp3`–`MP3/0011.mp3` |

Each show's tracks follow the previous show's, so changing a version count renumbers every later show; a `static_assert` rejects gaps or overlaps.

Every card uses the same numbers, but each DFPlayer's card holds its own recordings, so the two players in a cluster play different recordings of the same track together and no two clusters sound alike. The card images are kept in `AudioFiles-sa/Derek-DFPlayer-SD-Image--sa-vNN-ccNN`, one per card slot: cc01/cc02 are cluster controller 1's DFPlayers 1/2, cc03/cc04 are cluster controller 2's.

### Variation between cans and clusters

Every cluster runs the same firmware and the same tables, but no two cans or clusters play them in lockstep. Colors always come from the table, so each sequence keeps its color theme.

- **Each cluster plays different parts.** From its DIP-switch cluster ID and the sequence, a cluster rotates which table column each Derek plays (`(clusterId × 3 + sequence) mod 8`, distinct for IDs 0–7). It also decides whether to mirror the table's pan angles left/right.
- **Each Derek runs its own clock.** On a play command, each Derek starts 0–`kDerekStartSpreadMs` (700 ms) late. Each step it plays lasts `kStepTimeMinPercent`–`kStepTimeMaxPercent` (80–135%) of the table duration, drawn again every step, so the cans drift further apart as the show loops. Colors change when that Derek reaches the step.
- **Each step varies slightly.** Pan is offset by up to ±`kPanJitterDeg` (12°) and kept within `kSequencePanMin`–`kSequencePanMax` (30–150°). A raised lift stops up to `kLiftDipMaxDeg` (20°) below the table height; hidden (lift 0) poses are unchanged. Pan speed is `kPanStepMinDeg`–`kPanStepMaxDeg` (2–4°) per motion update, never faster than before.

The random draws are seeded from the cluster ID, sequence and command ID, so every cluster differs and every button press differs. Audio is not delayed: both DFPlayers start when the command arrives, so every cluster's sound starts and ends with the show. Rest and Test commands act on every Derek at once. Set `kDerekStartSpreadMs`, `kPanJitterDeg` and `kLiftDipMaxDeg` to 0, and both step-time percentages to 100, to return to lockstep (the part rotation and mirroring still apply).

Raises are staggered within a cluster: no two lift servos start raising within `kLiftRaiseStaggerMs` (20 ms) of each other, whichever Dereks or steps ask. This applies to sequences and to Test Up, where Dereks raise in Derek order. Lowering is never delayed. Set it to 0 to allow simultaneous raises.

Test Up/Down honor the MCU Test screen's Speedramp checkbox. Checked (the default), the lift moves at the normal ramped slew. Unchecked, the MCU sets `kTestFlagNoRamp` in the test byte and the lift jumps to its target in one update. Sequences always ramp.

Servo output matches the Halloween `derek-cluster` on the same hardware. Both axes map 0–180° to 500–2500 µs (lift is clamped to 170°). A channel is written only when its pulse changes, and then until the PCA9685 has acknowledged it `kServoRefreshPasses` (3) times. Writes go out in batches: every `kServoServiceIntervalMs` (5 ms), the next `kServoDereksPerService` (2) Dereks that owe writes, in round-robin order. That's at most 4 I2C writes at once, and all 8 Dereks are serviced every 20 ms. Raise the interval to space writes further apart. Once every servo has been at its target for `kServoSoftRestDelayMs` (1 s), the PCA9685 outputs are disabled through OE, so idle servos stop holding against the lid. The next movement re-enables them. Failed writes are counted per channel and retried, and the serial log prints them at most once per second as `PCA9685 write failures (channel:count): ...`.

## Test commands

`kPacketTest` (kind 5) carries a `TestAction` in the `sequenceId` byte. It stops any running sequence (audio already playing is not stopped) and changes one thing on all eight Dereks: lift to `kTestLiftUp`/`kTestLiftDown`, pan to `kTestPanLeft`/`kTestPanRight`, or every LED to red, green, blue, white or off. Servos slew there at the normal rate. A cluster built before this change ignores the packet.

## Radio and health

ESP-NOW runs on the fixed 2.4 GHz channel `kEspNowChannel` (1) in `src/SAProtocol.h`, which must match the MCU's copy. Status `healthFlags`: bit 0 PCA9685 answered on I2C, bit 1 DFPlayer 1 answered a volume query, bit 2 DFPlayer 2 answered. If the PCA9685 is absent, servo writes are skipped and LEDs, audio and radio continue. A DFPlayer that misses the boot-time probe (it may still be starting) is still sent play commands.

## Arduino dependencies

`sketch.yaml` pins the build: board `esp32:esp32:fri3d_2024_esp32s3` (the board selection `derek-cluster` uses), ESP32 core 3.3.12 (the MCU's core), Adafruit NeoPixel 1.15.5, Adafruit PWM Servo Driver Library 3.0.3, Adafruit BusIO 1.17.4, DFPlayerMini_Fast 1.2.4 and FireTimer 1.0.5. Compile with `arduino-cli compile --profile cluster-s3-sa derek-cluster-sa`, adding `-p <port> --upload` to flash.
