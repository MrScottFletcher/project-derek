# Project Derek DFPlayer SD-card image v03

Copy the complete contents of this folder to the root of every DFPlayer Mini SD card. Each card must contain the same `MP3` directory and identical numbered files.

v03 retains the exact v02 catalog and track numbering: v01 tracks `0501.mp3` through `0511.mp3`, 24 remote-trigger scene tracks `0512.mp3` through `0535.mp3`, and nine unassigned utility cues. The catalog is append-only: never renumber an existing track.

## Audio-level revision

All MP3s in this v03 image have been replaced with louder, normalized versions. Their filenames, DFPlayer track IDs, cue purposes, and QLC+ mappings are unchanged. Use this image consistently on every DFPlayer SD card. `SHA256SUMS.csv` was regenerated for the v03 audio content, and `audio-cues.csv` duration values were refreshed from the v03 files.

The cluster firmware currently initializes each DFPlayer at volume 22 (out of 30). Confirm the resulting volume with the installed amplifiers and speakers before the live display; lower the amplifier gain or firmware volume if the louder source material clips or distorts.

## Remote-trigger track map

| Fob / OSC path | Scenario | Original versions | DFPlayer tracks |
| --- | --- | --- | --- |
| A / `/derek/remote/A` | I Like Your Costume | `Remote_LikeYourCostume_01.mp3`–`_06.mp3` | 512–517 |
| B / `/derek/remote/B` | Oooh Scarey Costume | `Remote_OohScarey_01.mp3`–`_06.mp3` | 518–523 |
| C / `/derek/remote/C` | You're Welcome (after “Thank you”) | `Remote_YoureWelcome_01.mp3`–`_06.mp3` | 524–529 |
| D / `/derek/remote/D` | One of Us (hand eyeball puppet) | `Remote_OneOfUs_01.mp3`–`_06.mp3` | 530–535 |

All six source versions for each scene are present on every card. In QLC+, select a different track number from the applicable six-track range for each cluster/player to distribute the spoken variants. `audio-cues.csv` is the authoritative original-filename-to-track mapping.

## Unassigned utility cues

| Existing filename / track | Cue |
| --- | --- |
| `011.mp3` / 11 | Morse code |
| `012.mp3` / 12 | Modem connecting |
| `013.mp3` / 13 | Front desk bell ring |
| `014.mp3` / 14 | General Lee horn |
| `015.mp3` / 15 | Submarine dive alarm |
| `016.mp3` / 16 | Simple bell |
| `200.mp3` / 200 | Car Alarm Arming Chirp |
| `600.mp3` / 600 | Unable to Register with Central Server |
| `601.mp3` / 601 | Unable to connect to Wifi |

These files are retained for future use and have no QLC+ or firmware assignment yet.
