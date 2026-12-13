# Librarian Legend

This is Librarian Legend, a VCV rack plugin. It is a multi-track recorder for VCV Rack that supports polyphonic input via its polyphonic input port. I wanted to record my live jams and live sets with VCV Rack, but didn't have an accessible way of doing so, so I made this multi-track recorder. It was vibe coded with AI, open code specifically. I am not a software developer and I do not claim to be. If you are a user, then feel free to enjoy this plugin and report any bugs or errors that you find. And if you are a developer and you feel you can make a meaningful improvement to this plugin, then feel free to submit your contribution for review.

A Warrior Audio Labs multi-track recorder for VCV Rack, built
RackAccess-first: record up to 16 polyphonic stems plus a stereo master mix
to WAV (timestamped take folders, 16/24-bit), with arm-mandatory transport,
count-in, clock/run start-stop, timed auto-stop recording, auto-start on
signal, MIDI learn, and a tabbable Status field that speaks every state —
including native error dialogues with an OK button when something is wrong.

## Using Librarian Legend with VoiceOver and RackAccess

Tab order follows the panel groups. **Status** comes first and speaks the
current state (Stopped, Armed, Count-in, Recording, Stopped (timed
auto-stop), and errors).

**Transport:** **Arm** (every start path requires Arm first — the Record
button, external run/clock transport, and MIDI record all refuse with a
“Not armed” status and dialogue until armed), **Record**, **Stop**,
**Count-in enable** with **Count-in bars**, **Transport source** (Internal /
External clock), **Clock start/stop enable**, and **Clock transport mode**
(Start and stop / Start only / Stop only).

**Tempo:** **Tempo source** (Manual / Clock), **BPM** (40–300, spoken in
BPM), **Clock PPQN** (1 / 24 / 12 / 4 PPQN), and **Embed tempo metadata**
(BPM written into the WAV files).

**Timed recording:** **Timed Record Bars** (0–64 bars) and
**Timed Record Beats** (0–3 beats), spoken in bars/beats, with the
**Timed Auto-Stop** switch. When on, recording stops itself at exactly that
musical length, counted from the actual recording start (after any
count-in), in clock pulses or manual-BPM beats. Defaults (Off, 0 bars,
0 beats) mean unlimited recording, as before.

**Auto-start on signal** (context menu, default Off): choose Off / −40 dB /
−30 dB / −20 dB. While stopped or armed, any audio input crossing the
threshold (any stem channel or Master L/R, 5 ms hold, once per loud episode)
starts recording immediately, bypassing Arm and count-in by design; timed
length still applies.

**Recording options:** **Record stems**, **Record master mix**,
**Master trim**, **Monitor level**, and **Monitor source** (Master input /
Poly stems mix). Per-stem selection (which of the 16 stems record) is in the
context menu’s recorded-stems submenu, along with output folder choice,
recording name prefix, and bit depth (16/24, default 24). Takes land in
timestamped folders with one WAV per enabled stem (`Stem 01.wav` …) plus
`Master Mix.wav` when master recording is on.

**MIDI learn** (context menu) can map Arm, Record, Stop, Record stems toggle,
Record master mix toggle, Monitor level, and Monitor source to MIDI CCs or
notes, with clear/cancel learn. Config can be exported/imported as JSON, and
Reset settings restores defaults (including timed-record and auto-start).

## Controls reference

| Control | Range | Default | Spoken value |
|---|---|---|---|
| Count-in bars | 1–8 bars | 1 bar | bars |
| BPM | 40–300 BPM | 120 BPM | BPM |
| Timed Record Bars / Beats | 0–64 bars / 0–3 beats | 0 / 0 (unlimited) | bars / beats |
| Master trim / Monitor level | 0–200% display | 100% | percent |
| Status | read-only | — | current recorder state |

## Ports

| Port | Type | Notes |
|---|---|---|
| Polyphonic Stem Input | audio in (poly, 16ch) | stem channels 1–16 |
| Master Left / Right Input | audio in | stereo master mix input |
| Clock Input | CV in | external tempo clock |
| Run/Start-Stop Input | CV in | external transport |
| Monitor Left / Right Output | audio out | monitor source output |

## Building from source

Requirements: [VCV Rack](https://vcvrack.com/) 2.x and the
[Rack SDK](https://vcvrack.com/downloads/) for your platform, plus GNU Make and a
C++11 compiler. This plugin has no extra dependencies.

```
export RACK_DIR=/path/to/Rack-SDK
make            # build plugin.dylib / plugin.dll / plugin.so
make dist       # create dist/LibrarianLegend-<version>-<os>-<cpu>.vcvplugin
make install    # build and install into your Rack user plugins folder
```

On Windows, build inside MSYS2 (mingw64 shell) with the Windows Rack SDK.
GitHub Actions builds all four packages (macOS x64 and ARM64, Windows x64,
Linux x64) on every push; pushing a tag such as `v2.0.0` publishes them as a
GitHub Release (the tag must match the version in `plugin.json`).

Design notes live in `Librarian_Legend_Design_Spec.md` and
`Librarian_Legend_Control_Spec.md`.

## Installation

Manual install: unzip the `.vcvplugin` package into Rack’s user plugins folder
(`Documents/Rack2/plugins-mac-arm64/` on macOS ARM64, `plugins-win-x64/` on
Windows, `plugins-lin-x64/` on Linux), then restart Rack. Or use `make install`
when building from source.

## Licence

Librarian Legend is free software under the **GNU General Public License
v3.0 or later** (see the `LICENSE` file). Original implementation; no
third-party code or content is included.
