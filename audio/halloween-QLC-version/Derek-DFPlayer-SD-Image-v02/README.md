# Project Derek DFPlayer SD-card image v02

Copy the complete contents of this folder to the root of every DFPlayer Mini SD card. Each card must contain the same `MP3` directory and identical numbered files.

This image retains v01 tracks `0501.mp3` through `0511.mp3`, adds 24 remote-trigger scene tracks `0512.mp3` through `0535.mp3`, and includes nine unassigned utility cues. The catalog is append-only: never renumber an existing track.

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

These files are retained exactly as added and have no QLC+ or firmware assignment yet.

The v01 files are mono 44.1 kHz, 128 kbps CBR MP3. The remote scene additions are 192 kbps MP3. Source files remain untouched outside this image.
