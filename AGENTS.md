# AGENTS.md - Librarian Legend (Warrior Audio Labs)

## User context
- The user is a totally blind VoiceOver user running macOS.
- The user runs VCV Rack with the RackAccess plugin.

## Purpose
The purpose of this project is to design and build `Librarian Legend`, an accessible VCV Rack multi-track recorder module that adheres to and conforms to the RackAccess design philosophy.
This module must be compatible with RackAccess and must be easy for a blind VCV Rack user to use.

## Core design requirements (non-negotiable)
- RackAccess compatibility is first and foremost in every design decision.
- Accessibility, stability, reliability, and cross-machine compatibility are required for every feature, fix, and refinement.
- Do not make changes that reduce accessibility, stability, or cross-machine compatibility.
- Prefer standard VCV Rack widgets, params, ports, menus, and undo/history patterns so RackAccess can expose them reliably.
- Avoid mouse-only or hidden-gesture-only interactions for important actions.
- Give params, ports, and menu items clear, specific names.
- Group related controls sensibly next to each other. Keep functional groups contiguous in both panel layout and RackAccess tab order.

## Required references
- Primary local design reference: `/Users/studiomac/Documents/open code projects/VCV Rack accessible modules/Designing for Rec Access.md`
- RackAccess project: https://github.com/RaisedBar/RackAccess

Use the local "Designing for Rec Access.md" document as the primary design reference during all design and implementation work. Use the RackAccess project link for additional research when needed.

## Working approach
- Collaborate with the user to design modules.
- Every module design the user describes is for a separate VCV plugin/module package unless the user specifies otherwise.
- Carry out external research when needed to meet RackAccess compatibility, accessibility, stability, reliability, and cross-machine compatibility goals.
- When tradeoffs are needed, choose the option that best preserves RackAccess usability and predictable keyboard/screen-reader behavior.
- For complex modules (such as sequencers, trackers, and matrices), default to the focused-cell pattern described in the local design document unless the user explicitly requests a different design.

## Testing and validation workflow
- Do not gatekeep tasks on user testing or runtime validation requirements.
- The user is the tester and will user-test at the end of the full build cycle.
- Continue making progress between user test cycles; do not block design or build work while waiting for user runtime validation.
