# Memory Writes - Librarian Legend

## 2026-12-06 - Initial design decisions

### Project
- Name: **Librarian Legend** (Warrior Audio Labs)
- Separate VCV Rack plugin/module package.
- Purpose: accessible multi-track recorder for live VCV Rack sets (stems + optional master mix), RackAccess-first.
- Reference/inspiration: NYSTHI PolyRecorder concept (not copied code).

### Confirmed by user
- 16 stem channels in v1 (expandable later).
- Sample rate follows VCV Rack’s current sample rate.
- Record stems optional; record master mix optional (independent).
- Tempo: manual BPM + clock in, both supported.
- Clock signals can control start/stop recording (optional).
- User can choose internal/manual vs external clock control.
- Include master trim/input level and stereo monitor output (monitor source/level), no 16 per-stem trims in v1.
- MIDI learn support for buttons/controls.
- Front panel vs context menu split agreed (transport/audio/tempo on panel; folder/format/metadata/MIDI setup in menu).
- Controls must be grouped in sensible contiguous order for RackAccess.

### Files created
- `AGENTS.md`
- `Librarian_Legend_Design_Spec.md`
- `MemoryWrites.md`

### Next step
- Confirm remaining implementation details (count-in unit, MIDI learn scope, file naming/bit depth defaults, acid chunk details), then scaffold/build.

## 2026-12-06 - Build detail decisions
- Count-in: bars, user-definable, default Off.
- WAV bit depth default: 24-bit (16-bit optional).
- File saving: timestamped folder per take.
- File names: `Stem 01.wav` ... `Stem 16.wav`, `Master Mix.wav`.
- User can predefine file/take base name before recording; this belongs in context menu.
- MIDI learn scope (v1): Arm, Record, Stop, Record stems toggle, Record master mix toggle, Monitor level, Monitor source. Count-in not MIDI-learned. (Mainly transport + monitor volume.)
- Metadata target: BPM/tempo only (user changed mind; no time signature/loop points).
- External transport uses separate inputs: `Clock input` + `Run/start-stop input` (recommended/confirmed).

## 2026-12-06 - Planning docs
- Added `Librarian_Legend_Implementation_Plan.md`.
- Added `Librarian_Legend_Control_Spec.md`.
- Ready to scaffold when user asks.

## 2026-12-06 - Scaffold
- Scaffolded plugin/module (`plugin.json`, `Makefile`, `.gitignore`, `src/`, `res/`).
- Added basic RackAccess-ordered params/ports skeleton and monitor pass-through.
- Build passes (`make -j4 RACK_DIR="$HOME/Rack-SDK"`).

## 2026-12-06 - Recording engine first pass
- Implemented core recording engine (background writer thread, WAV 24-bit default, Rack sample rate).
- Timestamped take folder + `Stem 01-16.wav` and `Master Mix.wav`.
- Arm/Record/Stop buttons, count-in bars (manual BPM timing), basic external run/start-stop handling.
- Monitor source/level/trim and basic status reporting.
- Context menu: choose output folder, set recording name/prefix, show folder/status.
- Save/load folder/name/bit depth in JSON.
- Build passes. Not full v1 yet (MIDI learn, BPM metadata embedding, clock-tempo count-in refinement, bit-depth menu still pending).

## 2026-12-06 - Continued implementation
- Added bit depth menu (24-bit default / 16-bit).
- Added basic BPM metadata embedding (ACID tempo chunk, best-effort) when enabled.
- Added MIDI input + MIDI learn for agreed controls (Arm, Record, Stop, Record stems, Record master mix, Monitor level, Monitor source) and clear mappings.
- MIDI mappings saved in patch JSON.
- Build passes.
- Still pending/refinement: clock-driven count-in timing, richer transport edge cases, full QA sweep, dist/test build.

## 2026-12-06 - Wiring/sweep block
- Fixed wiring: `CLOCK_INPUT` and `TEMPO_SOURCE_PARAM` were not used; now wired.
- Count-in supports clock mode (4 clock pulses per bar when Tempo source=Clock and clock connected), with manual BPM fallback.
- Added basic transport/recording safety: unique take folder naming guard, buffer overflow guard, reset settings, clearer status messages.
- Verified all declared params/inputs/outputs are configured and present in widget.
- Build passes.
- Export/import config menu added. Clock PPQN configurable (1/4/12/24 PPQN, default 24 PPQN).
- ACID tempo chunk uses explicit 24-byte layout (type/root/reserved/numBeats/meter/tempo float).
- Remaining real-world limits: DAW ACID chunk support varies by DAW; file I/O is buffered/threaded simple v1.

## 2026-12-06 - Final implementation pass
- Clock/count-in now uses 24 PPQN (Ableton-style): 24 pulses/quarter, 96 pulses/bar (4/4), 16th-note resolution = 6 pulses.
- Added export/import config JSON menu, cancel MIDI learn, reset settings.
- Added filename sanitization.
- Dist builds.

## 2026-12-06 - Ready for first user test
- User asked to commit full state to memory and package test build.
- Implemented features (v1):
  - 16-stem poly input + master L/R input + monitor L/R output.
  - Arm/Record/Stop, count-in bars (default off), status.
  - Transport source Internal/External clock; separate Clock input + Run/start-stop input.
  - Clock PPQN configurable: 1/4/12/24 PPQN (default 24 PPQN, Ableton-style).
  - Tempo source Manual/Clock, BPM param.
  - Stems/master recording independent toggles.
  - Timestamped take folder, file names `Stem 01.wav`..`Stem 16.wav`, `Master Mix.wav`.
  - 24-bit default / 16-bit option.
  - BPM metadata embedded as 24-byte ACID chunk (tempo float) when enabled.
  - MIDI learn for Arm, Record, Stop, Record stems, Record master mix, Monitor level, Monitor source; clear/cancel learn.
  - Export/import/reset config menu.
  - Folder picker + recording name prefix.
- Known real-world test points: DAW BPM metadata recognition, 24 PPQN clock behavior with real clock sources, run/start-stop edge behavior, audio-thread file open/start hiccups.
- Dist: `/Users/studiomac/Documents/open code projects/Librarian Legend/dist/LibrarianLegend-2.0.0-mac-arm64.vcvplugin`
- Test build copied to: `/Users/studiomac/Desktop/test builds/mac/Librarian legend/LibrarianLegend-mac-arm64.vcvplugin`

## 2026-12-07 - Recorded-stems selection + stability/cleanup sweep
- Added context-menu `Recorded stems` submenu: Enable all stems, Disable all stems, Record only connected stems, and per-stem Stem 01-16 On/Off toggles.
- Disabled stems are skipped (no WAV file created) while keeping original stem numbers. Default is all enabled.
- Poly stems monitor mix now includes only enabled/recorded stems (matches recording selection).
- Stem selection saved/loaded in patch JSON (`stemEnabled`) and included in config export/import.
- Start-recording now errors clearly if Record stems is on but no stems are selected.
- Stability fixes: joined finished writer thread before re-start (avoids std::terminate), removed unused code/fields (`clockTrig` duplicate, `makeDir`, `applyMidiMap`, `lastError`, `currentTakePath`), added status mutex for status text access, made buffer overflow visible in status, made take-folder naming robust against collisions, cleaned includes, minor sanitization/ordering cleanup.
- Build verified clean (`make -j4 RACK_DIR="$HOME/Rack-SDK"`, normal macOS SDK libc++ warning only). No test build made.
- Async start/stop refactor: moved take-folder creation and WAV file open/header work off the audio thread into the background worker; stop is requested asynchronously (no audio-thread join/block while finalizing). Added STARTING/STOPPING states and worker control queue/condition variable. Kept status updates clear for accessibility.
- Extra race hardening: atomic sampleRate/bufferOverflowed, cancel-start handling when stop arrives during file open/startup.
- Arm-mandatory start gate (owner decision 2026-12-12, scope confirmed "every start path"): `beginArmOrRecord()` now returns with status "Not armed: press Arm first." when state is STOPPED, before the output-folder check. This single gate covers all three start paths that call it - panel Record button, external run/clock transport rising edge, and MIDI record mappings (CC and note) - because count-in completion reaches recording only via beginArmOrRecord. Arm (button or MIDI) sets ARMED from STOPPED as before; stopping returns to STOPPED so each take needs a fresh arm. Stop behaviour unchanged (run falling edge still stops/cancels from RECORDING/COUNT_IN/STARTING/ARMED per transport mode). Verified: snapshot diff = the 4-line gate only; compiles clean; packaged plain-named and clean-installed hash-verified (installed plugin.dylib SHA-256 f7dd696f61a3d71e474953a1a3ecbf6a8c545bd8608b78545fd90f42fd114042). Restart Rack; owner ear-test pending: run/clock start without arm must refuse with the status message, with arm must start (count-in included if enabled).
- Native error dialogue with OK button (owner request 2026-12-12): genuine errors ("Error: ..." statuses and the "Not armed: ..." refusal) now also pop up a native macOS alert (osdialog_message OSDIALOG_ERROR/OSDIALOG_OK - the same native dialogue Rack itself uses for errors; Rack-overlay dialogues are unusable under RackAccess per the Dec 11 rename-dialogue findings, so they were not used). Implementation: setStatus() queues the text into pendingError under the existing statusMutex BEFORE the same-text early return (so repeated identical refusals re-queue); the widget's existing step() (which already commits pending renames) takes and clears the queued message under the lock, releases it, then calls osdialog_message on the UI thread - never from audio/worker threads. Compiles clean; diff confined to LibrarianLegend.cpp (member, setStatus queueing, step merge - an initial duplicate step() compile error was corrected in-pass by merging into the existing step). Packaged plain-named and clean-installed hash-verified (installed plugin.dylib SHA-256 9310c5ff8bba55cb7840e0292c2c058c364e6d6542b9283b19b3d03e808ac07a).
- Auto-start on signal + timed recording (owner decisions 2026-12-12, built 2026-12-13): (1) Context-menu "Auto-start on signal" Off/-40/-30/-20 dB (default Off, saved in patch JSON as autoStartDb and config export). While STOPPED or ARMED, any audio input over threshold (any poly stem channel, Master L/R raw volts vs 5*10^(dB/20), 5 ms hold, one trigger per loud episode via latch) calls requestStartRecording directly - bypasses Arm and count-in by design; output-folder/target validation and error dialogue still apply. Manual/run-clock/MIDI starts still go through the arm-mandatory gate. (2) Timed recording: new enum-end params Timed Record Bars (0-64 snapped), Timed Record Beats (0-3 snapped), Timed Auto-Stop switch (default Off/0/0 = unlimited, prior behaviour). Length in beats = bars*4+beats, counted from actual recording start (init in requestStartRecording, so post-count-in; start frame never counted - sweep fix for a shared clock edge at the count-in->record transition). External tempo: clock PPQN pulses with PPQN captured at start; internal: manual BPM beat accumulator with captured PPQN. On expiry requests stop; final status reads "Stopped (timed auto-stop)" via atomic announce flag consumed by worker finalize sites. Panel grew one band: Timed Record row at y194 (Bars x18, Beats x48, Auto-Stop switch x78), rows below +32px, SVG regenerated 43x139.5mm (412px), screws use box.size.y. Audit: 28 widgets, no dups, min centre distance 30px, creation order monotonic top-bottom. Fixes in sweep: enum/config misplacement from the first edit pass corrected (configs live in constructor after Embed tempo metadata); PPQN capture; master-input sanitisation in checkAutoStart; Reset settings now also resets timed params/auto-start; BPM speaks with " BPM" unit (scanner RS-S02). Rack Scanner source mode after fix: 0 blockers, 15 warnings (all pre-existing RS-W02 band-label style for this panel, none for the new controls; Auto-stop artwork label added beside the switch), 3 heuristic RS-S02 suggestions on switch params that already speak labels. Packaged plain-named LibrarianLegend-mac-arm64.vcvplugin to test builds/mac/Librarian legend, clean-installed hash-verified (plugin.dylib SHA-256 7f4f952281af71a3c8ec4d7a7bfa153437a7648c4d28b7cf714db863e6a27c00). RESTART RACK. Owner ear tests pending: auto-start at each threshold (quiet room tone must not trigger, first hit must), timed stop exactness in clock and BPM modes with/without count-in, auto-start+timed combined.
- PENDING AMENDMENT DISCUSSED 2026-12-15 (not built): 32-channel
  recording via left-side expander with second poly input
  (stems 17-32, same-sample via expander message) + stem naming
  (Librarian-side stem names persisted in patch/config, files
  named accordingly with sanitisation/fallback, plus import of
  names from FD16 mixer-config JSON). Full record:
  Librarian_Legend_32Ch_Expander_Stem_Names_Amendment.md.
  Build only on owner go-ahead.
- 32CH EXPANDER + STEM NAMING BUILD COMPLETE+PUBLISHED 2026-12-15: v2.1.0. Left expander (new model LibrarianLegendExpander, own poly input, double-buffered SDK message, at most 1-sample bank skew) -> stems 17-32 files sample-aligned in same take folder; stems 17-32 join monitor mix + auto-start detection (owner decisions). Stem names per stem (32) persisted patch/config JSON, sanitised (illegal chars -> '-', cap 48, dedupe, fallback Stem NN), rename via menu text fields with deferred-commit pattern (scanner RS-W06 fix), FD16 mixer-config import (channels[].name / channelNames). Clean build; Rack Scanner 0 warnings. Hash-verified install ad4bb035...c597f8; copies to test-build (Librarian legend/) + live-machine (LibrarianLegend/); GitHub v2.1.0 4 assets. In Battlestation v1.9.10.
