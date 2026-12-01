# AGENTS.md — derek-cluster-sa

Folder-specific guidance for the standalone (Salvation Army Red Kettle) cluster firmware. The repository-root `AGENTS.md` still applies; this file adds what is specific to this sketch. See `README.md` here for the full behavior description.

## Scope
- This folder is the standalone cluster. Changes here do not apply to the Halloween `derek-cluster/` and must not be copied there unless asked.
- `src/SAProtocol.h` is shared with `derek-mcu-sa/` and must be changed in both folders together. Sequence variation is entirely cluster-side and needs no protocol or MCU change.
- Compile with `arduino-cli compile --profile cluster-s3-sa derek-cluster-sa`.

## Sequence model
- The sequence tables (`kChristmasSteps`, `kShoppingSteps`, `kThankYouSteps`, `kHelperSteps`) are shared choreography. Every cluster runs the same firmware and the same tables, and must not move or change color in lockstep with other cans or clusters.
- Each Derek has its own step clock in `DerekState` (`stepIndex`, `nextStepAtMs`). `advanceSequence()` advances each Derek separately through `advanceDerek()`. Do not reintroduce a single cluster-wide step index or apply one step to all eight Dereks at once.
- Per-cluster differences come from the DIP-switch cluster ID: `gPartRotation` (`(clusterId * 3 + sequence) % 8`, distinct for IDs 0–7) picks which table column each Derek plays, and `gPanMirror` mirrors pan angles. Keep the cluster ID as an input when changing how variation is chosen.
- Random draws use `VariationRng`, seeded in `startSequence()` from cluster ID, sequence and command ID. Keep it deterministic and allocation-free; do not use `random()` or `esp_random()` for choreography, so a given press is reproducible from the log.
- `variedPose()` applies per-step variation: pan jitter (`kPanJitterDeg`, clamped to `kSequencePanMin`–`kSequencePanMax`) and a lift dip (`kLiftDipMaxDeg`, never applied to hidden lift-0 poses). Step durations scale by `kStepTimeMinPercent`–`kStepTimeMaxPercent`. Start offsets come from `kDerekStartSpreadMs`. Pan speed per step is `kPanStepMinDeg`–`kPanStepMaxDeg`.
- Colors always come from the table. Variation may change when a Derek changes color, never which theme colors a sequence uses.
- Every show lasts `kSequenceDurationMs` (20 s), matching its audio files; then `advanceSequence()` rests every Derek.
- Audio is not delayed: both DFPlayers start the same track when the command arrives, via `playFromMP3Folder()` (by file name; never `play()`, which uses copy order). Each show cycles through its own `audioVersions` count, starting at its `firstAudioTrack` (`gNextAudioVersion`); tracks run consecutively across shows (enforced by `static_assert`), so changing a count renumbers later shows and their card files. Track numbers are the same on every card; each DFPlayer's SD card holds different recordings (one `AudioFiles-sa` image per card slot). Keep the numbering in the README's Audio table and the `AudioFiles-sa` card images in step with `kSequences`.
- Rest and Test act on every Derek at once, with no start spread or jitter, and use `kPanStepDefaultDeg`.

## Motion safety
- Every lift change goes through `scheduleLift()`, directly or via `setDerekTarget()`. It enforces cluster-wide raise slots (`gNextRaiseSlotAtMs`, `kLiftRaiseStaggerMs`) so no two lift servos start raising together, whichever Dereks or steps ask. Lowering is never delayed. Do not bypass it when adding behaviors.
- Variation must stay inside the configured limits: pan within `kSequencePanMin`–`kSequencePanMax`, lift at or below the table height and `kLiftMaxDeg`, and pan speed no faster than `kPanStepDefaultDeg`.
- Snap moves (`kLiftStepImmediateDeg`) are only for the MCU Test screen with Speedramp unchecked; sequences always ramp.

## Tuning
- Variation strength is set only by the named constants near the top of the sketch. Setting the start spread, pan jitter and lift dip to 0 and both step-time percentages to 100 returns to lockstep timing; part rotation and mirroring still apply.
- When changing variation behavior or its constants, update the "Variation between cans and clusters" section of `README.md` in the same change.
