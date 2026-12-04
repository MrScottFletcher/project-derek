# Project Derek DFPlayer SD-card image v01

Copy the complete contents of this folder to the root of every DFPlayer Mini SD card. Every card must contain the same `MP3` directory and identical numbered files.

The catalog is append-only: add a new source clip to the source folder, assign the next unused track ID in `audio-cues.csv`, build a new versioned card image, and never renumber existing tracks.

Files are mono 44.1 kHz, 128 kbps CBR MP3 for predictable DFPlayer playback. The source WAV files remain untouched outside this image.
