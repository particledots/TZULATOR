# Changelog

## 0.1.0 — milestone 1 (tested in Logic on both Macs 2026-12-09: works)

- One analog-style triangle-core oscillator per voice with five outputs: Square, Sawtooth, Triangle, Sine and
  Wavefold, each with its own level. Split reshapes the sawtooth. A band-limited wavefolder.
- Linear FM with Depth, AC / DC coupling and a Trad / Through-zero switch; the sawtooth turns over while the FM input
  is below zero.
- Hard sync with Up / Follow / Down, soft sync that reverses the triangle, and the Charge Direction (Reverse) button.
- Signal Router (FM input also to hard sync or to CV), CV input with Amount, switched to Wavefold or Split.
- Patch bay: To FM, To Sync, To Soft sync, To CV, fed by a built-in Source oscillator, Logic's side chain, one LFO, the
  envelope, velocity, mod wheel, aftertouch or the voice's own outputs.
- Coarse, Fine, LFO mode; ADSR envelope, Velocity, Env / Drone, Voices (Mono or 2 to 8), Glide.
- Pitch Snap, Scale (28) and Key; Quality 2x / 4x / 8x heavy (4x on first load).
- 13 factory presets (7 from the manual's patch examples, 6 of my own) and Init, level matched.
- The panel in the gold sections look, 720 x 806 units, Zoom 75 to 200% (saved with the project), live scopes, level
  lamps and core direction lamps.
- The complete control list (42 controls) is fixed from this version: `check/golden/layout-0.1.0.txt`. A project saved
  by 0.1.0 is stored in `check/golden/state-0.1.0.xml` and restored by every later version's check.
- Engine self-test, plugin-layer check (`TzulatorCheck`), auval and pluginval (both can fail the build).
- Tested in Logic on the M4 Mac mini and the Intel Mac: everything in the test list works. Details in the README's Test results.
