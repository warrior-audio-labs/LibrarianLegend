# Librarian Legend Design Spec

## Summary
Librarian Legend is a separate VCV Rack multi-track recorder module (Warrior Audio Labs) designed for recording live VCV Rack sets as individual stems.

It is RackAccess-first and based in concept on NYSTHI PolyRecorder (inspiration/reference), but implemented as a clean, accessible module.

## Goals
- Record live VCV Rack sets as individual stems.
- Optional master stereo mix recording.
- Accessible, stable, reliable, cross-machine compatible.
- Fully compatible with RackAccess (standard widgets/params/menus/ports, clear names, contiguous tab order).

## Confirmed decisions
- Plugin/module name: **Librarian Legend** (working name/display; technical slug/IDs to be finalized safely).
- Separate plugin/module package.
- Sample rate: **follow VCV Rack’s current sample rate** (v1).
- 16 stem channels in v1 (expandable later).
- Recording options are independent:
  - **Record stems** on/off
  - **Record master mix** on/off
  - User can record stems only, master only, or both.
- Tempo: **manual BPM + clock in** (both supported).
- Clock signals can control start/stop recording (optional).
- User can choose internal/manual control vs external clock control.
- Master trim/input level + stereo monitor output included (recommended). No 16 per-stem trims in v1.
- MIDI learn support for buttons/controls.

## Inputs and outputs
### Audio inputs
- `Polyphonic stem input` (16 channels)
- `Master left input`
- `Master right input`
- `Clock input` (tempo/count-in timing)
- `Run/start-stop input` (external transport control)

### Audio outputs
- `Monitor left output`
- `Monitor right output`

## Front panel controls (contiguous RackAccess groups)
### 1. Transport group
- `Arm` (button)
- `Record` (button)
- `Stop` (button)
- `Count-in enable` (switch)
- `Count-in bars` (or beats; clear unit)
- `Transport source` (Internal / External clock)
- `Clock start/stop enable` (Off/On)
- `Clock transport mode` (Start and stop / Start only / Stop only) as needed
- `Status` (readable param/text)

### 2. Recording options group
- `Record stems` (On/Off)
- `Record master mix` (On/Off)
- `Master trim` (dB/level)
- `Monitor level` (dB/level)
- `Monitor source` (Master input / Poly stems mix)

### 3. Tempo/metadata group
- `Tempo source` (Manual / Clock)
- `BPM` (manual)
- `Embed tempo metadata` (On/Off) (or include acid chunk option; see below)

### 4. Timed record group (added 2026-12-12, owner decision)
- `Timed Record Bars` (0-64 bars, snapped)
- `Timed Record Beats` (0-3 extra beats, snapped)
- `Timed Auto-Stop` (Off/On, default Off)
- Param IDs appended at the enum end so existing patches never remap. Panel grew one band (SVG 43 x 139.5 mm); rows below shifted down one 32 px band; widget creation order still matches panel order.

## Context menu (setup/less frequent)
- Auto-start on signal: Off / -40 dB / -30 dB / -20 dB (added 2026-12-12, owner decision; default Off)
- Choose output folder
- File naming/prefix options (user can predefine take/file base name before recording)
- Bit depth (16/24, default 24)
- Embed tempo/acid chunk options
- MIDI learn setup / clear mappings
- Export/import config JSON
- Reset settings

## File/format behavior
- WAV output.
- Follows Rack sample rate.
- One WAV file per enabled stem when stem recording is on.
- Separate stereo WAV master mix when master recording is on.
- Embed tempo metadata in WAV files (BPM). Acid chunk support planned/optional where practical.
- Safe file naming with timestamps/take numbers to avoid accidental overwrite.

## MIDI learn
- MIDI-learnable transport/buttons/controls (at least Arm, Record, Stop; extend as practical).
- Accessible learn flow with clear status and cancel.
- Standard Rack params remain primary; MIDI learn is an added control method.

## Clock/transport behavior (v1 intent)
- Internal mode: user controls start/stop manually (and/or MIDI-learned controls), manual BPM available.
- External clock mode: clock signals can control tempo and optionally start/stop.
- If count-in is enabled, recording starts after count-in completes.
- Auto-start on signal (2026-12-12): monitors all audio inputs (any poly stem channel, Master L/R). Level over the menu threshold must hold 5 ms; one trigger per loud episode (latch releases when level falls below threshold). Bypasses Arm and count-in as a deliberate opt-in menu setting; all other start validations (output folder, recording targets) still apply. Manual, run/clock and MIDI starts still require Arm first.
- Timed recording (2026-12-12): bars+beats length counted in clock PPQN pulses (external tempo) or manual-BPM beats (internal), starting at the actual recording start (after count-in; the start frame itself is never counted). Stops exactly at the musical boundary and announces "Stopped (timed auto-stop)".

## Accessibility / RackAccess requirements
- Standard Rack widgets/params/ports/menus only.
- No hidden/mouse-only actions for important functions.
- Clear names for every control/port/menu item.
- Contiguous functional grouping in panel layout and RackAccess tab order.
- Status must be readable (armed, count-in, recording, stopped, error).

## Confirmed implementation details
- Count-in: **bars**, user-definable, default **Off**.
- WAV bit depth default: **24-bit** (16-bit option in menu).
- File saving: each take in a **timestamped folder**.
- File names inside folder: `Stem 01.wav` ... `Stem 16.wav`, `Master Mix.wav`.
- User can predefine a base name/prefix before recording (context menu).

## Open implementation details
- Metadata when enabled (v1 target): **BPM/tempo only**.
- MIDI learn scope (v1): Arm, Record, Stop, Record stems toggle, Record master mix toggle, Monitor level, Monitor source (mainly transport + monitor; count-in not MIDI-learned).
- Clock timing rules (v1): separate `Clock input` and `Run/start-stop input` for reliable transport.
- Whether per-stem trims are added in a later version.

