# Project Derek: Animatronic Eyes in a Can

Project Derek is a distributed animatronic display made of tin cans with moving eyeballs inside. Each can is called a **Derek**. It can hide its eyes inside the can, rise up and push the lid open, look left and right, and light its eyes and spotlight in any color. Up to eight Dereks plug into one **cluster controller**, which also drives two MP3 players, speakers, and three PIR motion sensors. A **Master Control Unit (MCU)** coordinates the clusters over ESP-NOW wireless.

This repository holds everything needed to build and run the display: firmware, QLC+ show files, SD-card audio images, PCB designs, 3D-printable parts, and labels.

The same cluster hardware runs one of two independent systems:

| System | Used for | Show control | Firmware |
| --- | --- | --- | --- |
| **Halloween (QLC+)** | Halloween 2026 display | A PC running QLC+ sends Art-Net to the MCU. PIR events and RF remote presses go back to QLC+ as OSC. | [`derek-mcu/`](derek-mcu/), [`derek-cluster/`](derek-cluster/) |
| **Standalone (Holiday / Red Kettle)** | Salvation Army Red Kettle display, December 2026 | No PC. A touchscreen MCU starts shows that are stored in the cluster firmware. | [`derek-mcu-sa/`](derek-mcu-sa/), [`derek-cluster-sa/`](derek-cluster-sa/) |

The two systems use different wireless protocols (magic `0xD311` and `0x5341`) and cannot be mixed. Every MCU and cluster in an installation must run firmware from the same system.

---

## Contents

- [Repository layout](#repository-layout)
- [Hardware overview](#hardware-overview)
- [Halloween (QLC+) system](#halloween-qlc-system)
- [Standalone (Holiday) system](#standalone-holiday-system)
- [Audio SD-card images](#audio-sd-card-images)
- [Building and flashing firmware](#building-and-flashing-firmware)
- [PCBs, 3D parts and labels](#pcbs-3d-parts-and-labels)
- [Engineering guidelines](#engineering-guidelines)
- [Known gaps and gotchas](#known-gaps-and-gotchas)
- [License](#license)

---

## Repository layout

```text
project-derek/
├── derek-mcu/            Halloween MCU firmware (ESP32-S3): Art-Net in, OSC out, ESP-NOW to clusters
│   └── RX480E-QLC-Integration.md   RF fob remote wiring and QLC+ setup
├── derek-cluster/        Halloween cluster firmware (ESP32-S3)
│   └── qlc-fixtures/     QLC+ fixture definitions and channel map (README)
├── derek-mcu-sa/         Standalone MCU firmware for the Waveshare ESP32-C5 3.5" touchscreen
├── derek-cluster-sa/     Standalone cluster firmware with built-in show sequences
├── waveshare-test/       Header pin tester for the Waveshare ESP32-C5 board (bench tool, not part of the display)
├── qlcplus/              QLC+ workspaces, fixtures, input profile, animation catalog, generator scripts
│   ├── dereks-animation-library-v09.qxw   Current QLC+ workspace
│   ├── Fixtures/         derek-unit.qxf, derek-cluster-controller.qxf
│   ├── InputProfiles/    "Derek-MCU Triggers.qxi" (OSC inputs for PIR and remote)
│   ├── tools/            PowerShell scripts that generated each workspace version and the audio card image
│   ├── templates/        Agent guide template for the audio source folder
│   └── priorQLCfiles/    Earlier workspace versions (v01 to v08)
├── audio/
│   ├── halloween-QLC-version/        DFPlayer SD-card images v01 to v03 for the Halloween system
│   └── holiday-standalone-version/   One SD-card image per DFPlayer (cc01 to cc04) for the standalone system
├── kicad/
│   ├── cluster_split_kicad_revC/     Cluster controller PCBs: Logic Board and Servo Board, with Gerbers
│   └── derek-can-pcb/                Per-can interface board (RJ45 in, servos and LEDs out), with Gerbers
├── flux-ai-exports/      Earlier single-board cluster controller design (v2) exported from Flux.ai
├── 3d-files/             STL / 3MF printable parts: can mechanism, lids, platforms, enclosures, stencils
├── print/                Can labels (Mr. Label MR610 LibreOffice templates, Salvation Army soup-can label)
├── AGENTS.md             Design brief and coding rules for AI coding agents (also useful for humans)
└── LICENSE               MIT
```

Most subfolders have their own README with full details. This page is the overview and tells you where to look.

---

## Hardware overview

### A Derek (one can)

- **Two servos.** The pan servo aims the eyes left and right. The lift servo raises and lowers them: 0° is hidden inside the can and 170° is fully raised, which also pushes the lid open.
- **Four addressable RGB LEDs**, chained in this order: Spotlight LED 1, Spotlight LED 2, Right Eye, Left Eye.
- **Can interface PCB** ([`kicad/derek-can-pcb/`](kicad/derek-can-pcb/)), connected to the cluster with a straight-through RJ45 patch cable. This is **not Ethernet**. Do not plug it into network equipment.

  | RJ45 pin | Signal |
  | --- | --- |
  | 1, 2 | +5 V |
  | 3, 4 | GND |
  | 5 | Pan PWM |
  | 6 | Lift PWM |
  | 7 | LED data from the cluster |
  | 8 | LED data returned to the cluster |

### A cluster controller

- ESP32-S3 (Hosyond N16R8, 44-pin wide dev board). The firmware is built with the `fri3d_2024_esp32s3` board definition.
- PCA9685 16-channel PWM servo driver (two channels per Derek, up to eight Dereks).
- Addressable LED chain running through all eight cans.
- Two DFPlayer Mini MP3 modules with amplifiers and speakers.
- Three PIR sensors (left, center, right).
- 4-bit DIP switch that sets the cluster ID.

Cluster ESP32-S3 pin assignments are shared by both firmware systems. Do not change them unless you are also changing the PCB:

| GPIO | Function | GPIO | Function |
| --- | --- | --- | --- |
| 4–7 | Cluster ID DIP (ID0–ID3) | 14 | PCA9685 OE |
| 8 / 9 | I2C SDA / SCL | 15 / 16 | DFPlayer 2 TX / RX |
| 10 | LED data | 17 / 18 | DFPlayer 1 TX / RX |
| 11 / 12 / 13 | PIR left / center / right | | |

### MCUs

- **Halloween MCU:** an ESP32-S3 with a 2.42" 128×64 SSD1309 I2C OLED (GPIO 8/9). It also has a test-mode switch (GPIO4), All Up and All Down buttons (GPIO5 and GPIO6), and an RX480E 433 MHz RF receiver (GPIO15–18).
- **Standalone MCU:** a Waveshare ESP32-C5-Touch-LCD-3.5, with an RX480E RF receiver read through the board's I/O expander.

The RX480E must be powered from **3.3 V**. ESP32 GPIOs and the Waveshare expander inputs are not 5 V tolerant.

---

## Halloween (QLC+) system

```text
 QLC+ on a PC ──Art-Net (UDP 6454)──►  derek-mcu  ──ESP-NOW (0xD311)──►  derek-cluster × up to 15
      ▲                                    │                                   │
      └────────OSC (UDP 7700)──────────────┘◄──── status + PIR events ─────────┘
           PIR events, RF remote A–D
```

- **One Art-Net universe per cluster.** Universe 0 controls cluster 0, and so on.
- **Channels 1–14** are the *Derek Cluster Controller* fixture: active Dereks, apply outputs, emergency hide, status request, discovery, audio A/B track and trigger, and PIR.
- **Channels 15–102** are eight *Derek Unit* fixtures of 11 channels each: Pan, Lift, Spotlight RGB, Right Eye RGB, Left Eye RGB.
- The full channel map and patch addresses are in [`derek-cluster/qlc-fixtures/README.md`](derek-cluster/qlc-fixtures/README.md).

### Setting it up

1. **Install the QLC+ fixtures.** Copy `qlcplus/Fixtures/*.qxf` directly into your QLC+ user fixtures folder (for example `%USERPROFILE%\QLC+\Fixtures`). Do not put them in a manufacturer subfolder. Also copy `qlcplus/InputProfiles/Derek-MCU Triggers.qxi` into the QLC+ input profiles folder.
2. **Open the workspace.** Open `qlcplus/dereks-animation-library-v09.qxw`. It contains scenes, EFX, chasers, audio-cue functions, and a *Remote Trigger Scenes* Virtual Console page. [`qlcplus/Derek-Animation-Catalog-v09.md`](qlcplus/Derek-Animation-Catalog-v09.md) and [`qlcplus/Derek-QLC-Mapping-Reference-v09.md`](qlcplus/Derek-QLC-Mapping-Reference-v09.md) describe the shows and the audio track assigned to each player.
3. **Configure the network.** The MCU joins a Wi-Fi network as a station, using `kWifiSsid` and `kWifiPassword` in `derek-mcu.ino`. ESP-NOW then runs on that network's radio channel. Put the QLC+ PC on the same network, and point QLC+ Art-Net output at the MCU.
4. **Set the OSC return address.** In the MCU's serial console, use `osc host <ip>` to set the IP of the QLC+ PC. In QLC+, enable an OSC input universe on port 7700 for PIR events and the RF remote (`/derek/remote/A`–`D`). See [`derek-mcu/RX480E-QLC-Integration.md`](derek-mcu/RX480E-QLC-Integration.md).
5. **Load the audio cards.** Copy `audio/halloween-QLC-version/Derek-DFPlayer-SD-Image-v03/` to every DFPlayer card. See [Audio SD-card images](#audio-sd-card-images).
6. **Set cluster IDs.** Give each cluster a unique ID on its DIP switch, starting at 0. The cluster with ID *n* listens to universe *n*.

### MCU serial console (115200 baud)

Useful commands:

| Command | What it does |
| --- | --- |
| `list` | Lists the clusters that have registered with the MCU |
| `artnet` | Shows Art-Net status |
| `radio` | Shows ESP-NOW status |
| `showstate` | Shows the current show state |
| `osc host <ip>` | Sets the QLC+ PC address for OSC |
| `speed fast\|medium\|slow` | Sets the movement speed |
| `dmx`, `audio`, `hide`, `track`, `eyes` | Manual per-cluster or per-Derek test commands (see `derek-mcu.ino`) |

---

## Standalone (Holiday) system

```text
 Waveshare C5 touchscreen (derek-mcu-sa) ──ESP-NOW ch 1 (0x5341)──► derek-cluster-sa × N
   4 show buttons, Rest/Hide, Test             ◄── status reports ──
   RF fob A–D, serial 1–4 / 0 / R
```

The clusters store the choreography themselves. The MCU only sends short commands: Discover, PlaySequence, Rest, Test, and Status.

| Show | Touch button / RF fob | Audio versions |
| --- | --- | --- |
| 1 Merry Christmas | A | 4 |
| 2 Going Shopping | B | 3 |
| 3 Thank You for Your Donation | C | 2 |
| 4 Santa's Helper | D | 2 |

- Each show runs for 20 s and then all Dereks rest. **Rest / Hide** lowers, centers, and blacks out every Derek and stops the audio.
- Each press of a show plays the next audio version of that show. After the last version it wraps back to the first.
- The cans do not move in lockstep. Each cluster uses its DIP-switch ID to pick which part each Derek plays, and each Derek runs on its own slightly randomized clock with small pan and lift variations. The tuning constants are explained in [`derek-cluster-sa/README.md`](derek-cluster-sa/README.md).
- **Test mode:** tap the gear icon at the top left of the screen. Test mode can raise, lower, and pan every Derek, and set all of their LEDs to one color. It is useful for checking wiring before a show.
- ESP-NOW is fixed to 2.4 GHz channel 1. `src/SAProtocol.h` exists in **both** `derek-mcu-sa/` and `derek-cluster-sa/`, and the two copies must always be changed together.

More detail: [`derek-mcu-sa/README.md`](derek-mcu-sa/README.md) covers the display, RF wiring, buttons, and the LVGL memory note. [`derek-cluster-sa/README.md`](derek-cluster-sa/README.md) covers the sequence format, variation, servo servicing, and health flags.

---

## Audio SD-card images

Each DFPlayer reads `/MP3/NNNN.mp3` from a FAT32 SD card. To make a card, copy the **contents** of an image folder to the card root. The firmware sets the DFPlayer volume to 22 of 30. Check the level with the real amplifiers before a show.

| Folder | System | How to use it |
| --- | --- | --- |
| `audio/halloween-QLC-version/Derek-DFPlayer-SD-Image-v03/` | Halloween | **Current.** Put the same image on every card. It has tracks 0501–0511 (quotes and SFX), 0512–0535 (six versions of each RF-remote scene), and some utility cues. `audio-cues.csv` is the authoritative catalog, and `SHA256SUMS.csv` lets you verify a card. |
| `…-v01`, `…-v02` | Halloween | Older versions, kept for reference. |
| `audio/holiday-standalone-version/Derek-DFPlayer-SD-Image--sa-v01-ccNN/` | Standalone | **One image per card slot.** cc01 and cc02 are cluster 1's DFPlayers 1 and 2. cc03 and cc04 are cluster 2's. Every card uses the same file names (0001–0011), but each one holds different recordings, so the voices are different on every player. |

Halloween track IDs are **append-only**: never renumber or reuse an ID. To add audio, give it the next free ID, add it to `audio-cues.csv`, and publish a new versioned image. `qlcplus/tools/Build-DerekAudioCardImage.ps1` builds an image from WAV sources with ffmpeg. Its default paths point at the original author's Google Drive, so pass your own `-SourceRoot`, `-CardImageRoot`, and `-FfmpegPath`.

Some of the Halloween clips are excerpts from commercial films and TV. Check that you have permission to use third-party audio before any public performance.

---

## Building and flashing firmware

All firmware is Arduino code for ESP32 boards using the **ESP32 Arduino core** (`esp32:esp32`, 3.3.12 for the pinned sketches). Each folder is a standalone sketch: the `.ino` is at the root and any helper sources are in `src/`.

### Arduino CLI (recommended for the pinned sketches)

```powershell
arduino-cli compile --profile waveshare-c5-sa derek-mcu-sa
arduino-cli compile --profile cluster-s3-sa derek-cluster-sa
arduino-cli compile --profile waveshare-c5-test waveshare-test
```

Add `-p COMx --upload` to flash. The profiles in each `sketch.yaml` pin the board options and the library versions.

> `derek-cluster-sa` keeps its profile in `sketch.yaml.disabled`. That name lets it build in the Arduino IDE / VS Code extension without the profile getting in the way. To use the `cluster-s3-sa` profile with arduino-cli, rename it to `sketch.yaml`. Its `port:` line is also missing a line break, so fix that too.

### Arduino IDE / VS Code (Halloween sketches)

`derek-mcu` and `derek-cluster` have no `sketch.yaml`. Select:

- **Board:** `esp32:esp32:fri3d_2024_esp32s3`
- **USB Mode:** Hardware CDC
- **CPU:** 240 MHz
- **Flash Mode:** QIO
- **Loop and Events core:** 1

| Sketch | Libraries |
| --- | --- |
| Both cluster sketches | Adafruit NeoPixel 1.15.5, Adafruit PWM Servo Driver Library 3.0.3, Adafruit BusIO 1.17.4, DFPlayerMini_Fast 1.2.4, FireTimer 1.0.5 |
| `derek-mcu` | Only libraries bundled with the ESP32 core (WiFi, ESP-NOW, Preferences, Wire) |
| `derek-mcu-sa` | LVGL **8.4.0**, using the `lv_conf.h` included in the sketch folder |

Build output goes to each sketch's `build/` folder. It is git-ignored, and so are `.vscode/` settings.

### Bench tool: `waveshare-test`

Flash this sketch to a Waveshare ESP32-C5 board to see the live level of every header pin as a touchscreen tile. It was used to work out how to wire the RF receiver. See [`waveshare-test/README.md`](waveshare-test/README.md).

---

## PCBs, 3D parts and labels

### Cluster controller PCBs: [`kicad/cluster_split_kicad_revC/`](kicad/cluster_split_kicad_revC/)

The controller is split into two boards connected by a JST cable. The folder name says Rev C, but the boards have been revised past that.

- **Cluster_Logic_Board** (current Gerbers are Rev H, 2026-08-16) holds the ESP32-S3, both DFPlayers, the ID DIP switch, and the PIR and OLED headers. Start with its `README.md`. `ESP32_Pin_Assignments.h` and the pin audit CSV are verification aids.
- **Cluster_Servo_Board** (current Gerbers are Rev F, 2026-08-16; older Gerbers are in `gerber/old/`) holds the PCA9685 carrier and eight RJ45 jacks, one per can.
- `README_FIRST.txt`, `BOM.csv`, `INTERCONNECTS.csv`, and `FOOTPRINTS_REV_*.csv` cover footprint caveats, the bill of materials, and board-to-board wiring.
- Before ordering boards, measure the Hosyond ESP32-S3 with calipers, and run ERC/DRC in KiCad.

### Can PCB: [`kicad/derek-can-pcb/`](kicad/derek-can-pcb/)

Derek_CAN_v4, with current Gerbers in `Gerbers/Derek_CAN_v4b-2026-08-16.zip`. The board has a 1000 µF bulk capacitor, a 100 nF decoupling capacitor, and a 330 Ω LED data resistor.

### Earlier design: [`flux-ai-exports/`](flux-ai-exports/)

This is the v2 single-board cluster controller from Flux.ai, kept for reference. It includes the ODB++, EDIF, IPC-D-356, BOM, and design-review PDF. The KiCad split boards above replaced it.

### 3D-printed parts: [`3d-files/`](3d-files/)

The file names describe each part. When there are several versions, the highest version number is usually the latest. `qtyN` / `xN` in a name means a 3MF plate laid out with N copies.

| Group | Files |
| --- | --- |
| Can mechanism | `Chassis…`, `Carriage…`, `Spur Gear…`, `Mech_…` (the v19 chassis has more room for the carriage), `Servo Horn …` eye mounts and pinion |
| Lids and rings | `DerekCanLidAssembly_75_…` and `_85_…` for 75 mm and 85 mm cans (`Trans` = print in transparent filament) |
| Platforms | `DerekCan_Platform_75…`, plus a hole template, spot cover, and wire cover |
| Enclosures | `MCU Enclosure`, `Cluster Board Mount Plate`, `Cluster Logic Board mount`, `PowerSupply Base`, `Audio Amp Box`, `SpeakerCanMount`, `WxEnclosure Cable Holder`, `Waveshare Hand Remote` |
| PIR housings | `PIR_Housing_A…`, `pir_housing_m12` |
| Props | `Crate Stencil …` and `Box Stencils` for "US Govt" / "Do not open" crate lettering |

### Labels: [`print/`](print/)

- Mr. Label MR610 templates (LibreOffice `.odt`) for the RJ45 cables that connect universes and Dereks, and for can labels for units 1–4 and 5–8.
- Salvation Army soup-can label artwork (PNG/JPG, with a layered PSD).

---

## Engineering guidelines

These rules are written in full in [`AGENTS.md`](AGENTS.md). The most important ones:

- **Don't remap hardware.** Leave pin assignments, servo channels, LED order, PIR inputs, and DFPlayer UARTs alone unless the PCB is changing too.
- **The MCU orchestrates and the cluster owns the hardware.** Clusters keep running whatever hardware is still working and report health back to the MCU.
- **Use non-blocking `millis()` scheduling.** Avoid `delay()` at runtime. Clamp every servo target to its configured limits.
- **Treat wireless packet formats as contracts.** When a packet format changes, update the sender and receiver in the same change.
- Use named constants instead of magic numbers. Keep serial logging concise. Give persistent settings explicit, safe defaults.

---

## Known gaps and gotchas

- **Wi-Fi credentials are hard-coded.** The Halloween MCU's Wi-Fi SSID and password are in `derek-mcu.ino`. Change them for your network, and don't publish real credentials.
- **Some paths in the docs are out of date.** `derek-cluster-sa/README.md` refers to `AudioFiles-sa/…`, and some audio READMEs refer to `AudioFiles/`. In this repository those folders are `audio/holiday-standalone-version/` and `audio/halloween-QLC-version/`.
- **QLC+ fixture copies.** `derek-cluster/qlc-fixtures/` and `qlcplus/Fixtures/` both contain the fixture files. Treat `qlcplus/Fixtures/` as the copy QLC+ uses, and keep the two in sync.
- **Missing documentation.** There is no complete wiring harness diagram, power-distribution guide, or per-Derek calibration workflow yet.

## License

MIT. See [LICENSE](LICENSE). The Waveshare display and touch driver code in `derek-mcu-sa/src` and `waveshare-test/src` is under Waveshare's own license (`src/WAVESHARE-LICENSE.txt`).
