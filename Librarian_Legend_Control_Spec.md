# Librarian Legend Control Spec (v1)

RackAccess-first: clear names, standard controls, contiguous functional groups.

## Ports (top-level)
### Inputs
- `Polyphonic stem input` (16 channels)
- `Master left input`
- `Master right input`
- `Clock input`
- `Run/start-stop input`

### Outputs
- `Monitor left output`
- `Monitor right output`

## Panel param order (contiguous groups)

### Transport group
1. `Arm`
2. `Record`
3. `Stop`
4. `Count-in enable`
5. `Count-in bars`
6. `Transport source` (Internal / External clock)
7. `Clock start/stop enable`
8. `Clock transport mode` (Start and stop / Start only / Stop only)
9. `Status` (readable)

### Recording options group
10. `Record stems`
11. `Record master mix`
12. `Master trim`
13. `Monitor level`
14. `Monitor source` (Master input / Poly stems mix)

### Tempo/metadata group
15. `Tempo source` (Manual / Clock)
16. `BPM`
17. `Embed tempo metadata`

### Timed record group
18. `Timed Record Bars` (0-64, snapped, spoken with "bars" unit)
19. `Timed Record Beats` (0-3, snapped, spoken with "beats" unit)
20. `Timed Auto-Stop` (Off/On)

## Context menu
- `Auto-start on signal` (Off / -40 dB / -30 dB / -20 dB)
- `Choose output folder...`
- `Set recording name/prefix...`
- `Bit depth` (24-bit default / 16-bit)
- `Embed tempo metadata` (On/Off)
- `MIDI learn: Arm`
- `MIDI learn: Record`
- `MIDI learn: Stop`
- `MIDI learn: Record stems toggle`
- `MIDI learn: Record master mix toggle`
- `MIDI learn: Monitor level`
- `MIDI learn: Monitor source`
- `Clear MIDI mappings`
- `Export config JSON...`
- `Import config JSON...`
- `Reset settings`

## Notes
- Auto-start on signal (owner decision 2026-12-12): context-menu threshold, default Off. While stopped or armed, any audio input crossing the threshold (5 ms hold, episode latch) starts recording immediately, bypassing Arm and count-in by design; timed length still applies, counted from the actual start. Still requires an output folder and a recording target.
- Timed recording (owner decision 2026-12-12): with Timed Auto-Stop On and a non-zero bars+beats length, recording stops itself at that exact musical length (clock PPQN pulses, or the manual BPM beat accumulator), counted from the actual recording start after any count-in. Length and PPQN are captured at start; changing them mid-take takes effect next take. Final status reads "Stopped (timed auto-stop)". Defaults Off / 0 bars / 0 beats = unlimited, preserving prior behaviour.
- Count-in default Off.
- Sample rate follows VCV Rack sample rate.
- File names inside timestamped folder: `Stem 01.wav`..`Stem 16.wav`, `Master Mix.wav`.
