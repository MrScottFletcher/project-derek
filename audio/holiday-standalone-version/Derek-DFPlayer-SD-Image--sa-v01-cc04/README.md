# Derek SA DFPlayer SD-card image v01 — card cc04

Standalone (Salvation Army Red Kettle) card image for **one DFPlayer card slot: cluster controller 2, DFPlayer 2** (UART TX GPIO15 / RX GPIO16). There are four card images, one per DFPlayer in the two cluster controllers:

| Card image | Cluster controller | DFPlayer |
| --- | ---: | ---: |
| `…-cc01` | 1 | 1 |
| `…-cc02` | 1 | 2 |
| `…-cc03` | 2 | 1 |
| `…-cc04` | 2 | 2 |

Every card uses the same 11 file names but holds its own recordings. When a show starts, both DFPlayers in a cluster play the same track number at the same time, so this card's version plays together with the cc03 card's version of the same track.

This catalog is separate from the Halloween card images in `AudioFiles/`; its numbers do not continue that catalog.

## Making the card

Format the SD card FAT32 and copy the complete contents of this folder to the card's root, so the card has `/MP3/0001.mp3` … `/MP3/0011.mp3`. Label the card "cc04 — cluster 2, DFPlayer 2".

The firmware selects files by name from `/MP3` (`playFromMP3Folder`), so copy order does not matter. The folder name `MP3` and the four-digit names are required.

## Track list

Each press of a show plays that show's next version, wrapping back to version 1 after its last. After a power cycle each show starts again at version 1. The show's motion runs 20 s, then the Dereks hide.

| File | Show (MCU button / RF fob) | Version | Length |
| --- | --- | ---: | ---: |
| `MP3/0001.mp3` | Merry Christmas (A) | 1 of 4 | 16.8 s |
| `MP3/0002.mp3` | Merry Christmas (A) | 2 of 4 | 21.7 s |
| `MP3/0003.mp3` | Merry Christmas (A) | 3 of 4 | 15.2 s |
| `MP3/0004.mp3` | Merry Christmas (A) | 4 of 4 | 21.8 s |
| `MP3/0005.mp3` | Going Shopping (B) | 1 of 3 | 18.4 s |
| `MP3/0006.mp3` | Going Shopping (B) | 2 of 3 | 15.9 s |
| `MP3/0007.mp3` | Going Shopping (B) | 3 of 3 | 20.1 s |
| `MP3/0008.mp3` | Thank You for Your Donation (C) | 1 of 2 | 16.7 s |
| `MP3/0009.mp3` | Thank You for Your Donation (C) | 2 of 2 | 20.4 s |
| `MP3/0010.mp3` | Santa's Helper (D) | 1 of 2 | 19.7 s |
| `MP3/0011.mp3` | Santa's Helper (D) | 2 of 2 | 19.9 s |

`audio-cues.csv` lists the same tracks with measured lengths. When a recording is replaced, update its `duration_ms` (and `source_file`, if the original recording is kept elsewhere).

The firmware sets DFPlayer volume to 22 of 30; check the level with the installed amplifiers and speakers.
