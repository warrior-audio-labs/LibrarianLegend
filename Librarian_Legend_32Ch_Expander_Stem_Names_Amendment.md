# Librarian Legend Amendment — 32-Channel Expander + Stem Naming (PENDING BUILD)

Status: **discussed and designed 2026-12-15, NOT built.**
Pending build like the rest of the queue; build only on owner
go-ahead. This document is the reference record of the
discussion so a future build session can implement from it
without re-deriving decisions.

## Part A — 32-channel recording via expander (pending)

### Problem
VCV polyphonic cables carry a maximum of 16 channels, so
Librarian Legend's single poly stem input caps recording at
16 stems. Owner asked whether an expander with a direct
polyphonic input could give 32-channel recording.

### Decision (owner discussion 2026-12-15)
- Add a **left-side expander module** (standard Rack expander
  slot immediately left of Librarian Legend) with its **own
  direct polyphonic audio input** (second 16-channel cable =
  stems 17–32).
- Each audio sample the expander fills an expander-message
  struct (16 floats + channel-count) that the main
  module reads in its `process()` — the same proven
  double-buffered pattern as the suite's Crossfire/FD16
  expanders. Per the SDK pattern the bank-2 samples reach
  the main module with **at most one sample of latency**
  (20 µs at 48 kHz — musically irrelevant, documented here
  for honesty rather than claiming same-sample).
- Main recorder writes **Stem 17.wav … Stem 32.wav** in the
  same timestamped take folder, governed by the same
  transport (Arm/Record/Stop, count-in, timed record,
  auto-start, MIDI learn, tempo metadata).
- No second poly input on the main panel (expander keeps the
  main panel/patches unchanged; users not needing 32 stems
  don't pay tab-walk cost).
- Unpatched expander channels contribute silence (files still
  written when stem recording is on, consistent with main
  behaviour); expander absent mid-take = stems 17–32 silence,
  main 16 unaffected.
- Expander stems **join** the "Poly stems mix" monitor source
  (owner confirmed 2026-12-15): monitoring sums all recorded
  stems. Remaining builder-freeze items for build time: worker
  queue widened to 32 channels (single interleaved queue
  recommended); auto-start level detection includes expander
  channels.

### Constraints recorded
- One cable can never carry 32 channels (Rack 16-channel
  poly limit) — the expander's second cable is the mechanism.
- An expander *output* alone does not add recording inputs
  (playback/monitor only); recording needs the input cable.
- Expander must remain adjacent to function (standard Rack
  expander behaviour).

## Part B — Stem naming from mixer channel names (pending)

### Problem
Owner example: FD16 channels named Kick 1/Kick 2/Kick 3
recorded into Librarian Legend should produce stems named
after those channels instead of `Stem 01.wav` etc.

### Decision (owner discussion 2026-12-15)
Automatic transfer over the poly cable is **not possible**
(audio-only cables carry no metadata; FD16 and Librarian are
separate main modules, so expander messaging between them is
not applicable — FD16's expander slot is its own expander).
Two supported routes, both to be built:

1. **Stem names inside Librarian Legend (core):** per-stem
   name settings (text fields, FD16-style rename flow in
   context menus), persisted in module JSON and in
   Librarian's config export/import. At record time files are
   named `<sanitised stem name>.wav`; empty name falls back
   to `Stem NN.wav`.
2. **Import from FD16 mixer config (convenience):** menu
   action importing an `fd16-mixer-config.json` export,
   adopting its per-channel `name` values in channel order
   into stem names 1–16 (and 17–32 positions if present in a
   future extended config). Both formats are Warrior Audio
   Labs-owned, so this is a straightforward parser addition.

Filename sanitisation (builder freeze): strip/replace illegal
characters (`/ \ : * ? " < > |` and control chars → `-`),
trim whitespace, cap length (builder constant, e.g. 64 chars),
de-duplicate within a take (`Name.wav`, `Name (2).wav`, …),
never allow empty/traversal names. Stem naming applies to
stems only; `Master Mix.wav` naming unchanged.

### Accessibility notes
Rename text fields follow the FD16 pattern (focusable text
fields, VoiceOver-typable, Escape cancels without saving —
builder to confirm against RackAccess text-field conventions
at build). No mouse-only steps. Import action is a standard
file dialog menu item with spoken status confirmation
("Imported 16 stem names from FD16 mixer config").

## Compatibility
Amendment is additive: new expander module in the same
plugin package; new stem-name JSON keys and config keys
appended/optional so existing takes, configs, and patches
load unchanged (names default empty = current Stem NN
behaviour). Enums on the main module unchanged; expander is
a new model. Manifest stays 2.x (version bump at build per
suite practice).

## Acceptance preview (for the future build checklist)
- [ ] Expander left of main: 32 stems record sample-aligned
      (bank 2 same-sample), correct filenames/order.
- [ ] Expander absent/unpatched: main 16 stems record as today.
- [ ] Stem names: custom names produce correctly named files;
      empty names fall back; duplicates/illegal chars sanitised.
- [ ] FD16 config import populates names; spoken status
      confirms count; names persist patch save/reload + config
      export/import round-trip.
- [ ] Full sweeps + panel audit (expander panel) clean before
      packaging; publish on owner go-ahead per default suite
      procedure (ChipDream standing procedure does not apply).
