# Librarian Legend Implementation Plan

## Status
Design spec locked enough to scaffold and build v1.

## v1 scope
- 16 stem recording channels via polyphonic input
- Optional master stereo mix recording
- Follow VCV Rack sample rate
- WAV output (24-bit default)
- BPM metadata embedding (optional)
- Count-in in bars (default off)
- Manual + clock tempo; internal/external transport source
- Separate clock and run/start-stop inputs
- Master trim + stereo monitor output
- MIDI learn for selected controls
- RackAccess-first panel/menu/order

## Phase 1 - Scaffold
- [ ] Create plugin skeleton (`plugin.json`, `Makefile`, `src/`, `res/`, `.gitignore`)
- [ ] Set metadata (plugin/module name `Librarian Legend` / safe slug IDs, version `2.0.0`, license GPL-3.0-or-later)
- [ ] Compile empty module

## Phase 2 - Core params/ports/layout (stable IDs)
- [ ] Define stable IDs for params/inputs/outputs/lights
- [ ] Add ports: poly stem input, master L/R input, clock input, run/start-stop input, monitor L/R output
- [ ] Add transport/recording/tempo/monitor params in contiguous RackAccess order
- [ ] Add panel layout and clear labels

## Phase 3 - Recording engine
- [ ] Folder selection and timestamped take folder creation
- [ ] WAV writer (24-bit default, 16-bit option) at Rack sample rate
- [ ] Stem file naming: `Stem 01.wav`..`Stem 16.wav`
- [ ] Master mix naming: `Master Mix.wav`
- [ ] Record stems/master independently (on/off)
- [ ] Safe start/stop, no overwrite, clear error/status handling

## Phase 4 - Transport/count-in/clock
- [ ] Internal transport mode (manual controls)
- [ ] External clock mode (clock input + run/start-stop input)
- [ ] Count-in bars (default off)
- [ ] Status reporting: Armed, Count-in, Recording, Stopped, Error

## Phase 5 - Metadata and monitor
- [ ] Optional BPM metadata embedding
- [ ] Monitor source select (master input / poly stems mix)
- [ ] Master trim and monitor level
- [ ] Monitor output behavior stable and non-clipping where practical

## Phase 6 - MIDI learn and config
- [ ] MIDI learn for v1 scope (Arm, Record, Stop, Record stems, Record master mix, Monitor level, Monitor source)
- [ ] Clear/cancel learn, status feedback
- [ ] Config JSON save/load/export/import (folder/prefix/settings/mappings)

## Phase 7 - Quality pass
- [ ] Build/dist
- [ ] NaN/Inf safety on audio paths
- [ ] No crashes on missing folder/permissions/device errors (report status)
- [ ] RackAccess naming/order review
- [ ] Memory/docs update

## Risks / notes
- File I/O must not block audio thread badly (use safe buffering/threading approach).
- Clock/start-stop behavior must be deterministic and debounced.
- WAV metadata support should be minimal/safe (BPM only).
- Keep controls simple; avoid 16 per-stem trims in v1.
