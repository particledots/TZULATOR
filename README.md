# TZULATOR

An original AU instrument (also built as VST3) for Logic Pro: one analog-style triangle-core oscillator with square,
sawtooth, triangle, sine and wavefolded outputs, through-zero FM, hard and soft sync and a patch bay. Inspired by the
Instruō neóni. It is not a copy, contains no Instruō code or artwork, and is not affiliated with Instruō. The module's
manual was used only to understand what the controls do.

Status: **finished (version 0.1.0).** Tested in Logic: works.

## The panel

The panel is in the "gold sections" look of Anamnesis 0.3.1: black, gold hairline frames grouping the controls, gold
lines showing how the signal moves, cream knob caps inside gold range arcs, and blue lamps as the only colour (they
mean "on" or "chosen"). From the top:

- **Preset / Quality**. The factory presets (below) and the Quality menu.
- **Side chain** (Gain and a lamp that lights while sound arrives), **Source osc** and **LFO**: the three outside
  sources. Their lines run down into the patch bay.
- **Patch**: four rows (**To FM, To Sync, To Soft, To CV**) and a column for every source. Click a lamp to patch that
  source; click the lit lamp to unplug. Each row takes one source at a time. The two sync rows take only the Source
  oscillator, the side chain or the LFO.
- **Sync** (hard sync direction and the **Reverse** button), **FM** (Depth, AC / DC, Trad / Thru-zero, Router) and
  **CV** (Amount, and Wavefold or Split).
- **Oscillator**: Coarse, Fine, the LFO switch, two lamps that show whether the core is running forwards, backwards or
  both, Pitch Snap, Scale and Key.
- **Square, Tri, Sine, Sawtooth, Wavefold**: the five outputs, each with a live scope, its level and a lamp. Split is
  in the Sawtooth section; the Wavefold fader is in the Wavefold section.
- **Voices** (and Glide), **Envelope** (with Velocity and Env / Drone) and **Output** (a scope of the mix, level lamps
  and Volume).

The panel is 720 x 806 units and opens at 100%. The **Zoom** menu (top right) offers 75% to 200% and is saved with the
project. The fixed artwork is drawn once into a stored picture; 30 times a second only the scopes, the lamps and
anything that has changed are redrawn, and nothing is drawn while the window is closed.

A control that does nothing at the moment is dimmed but still works (so it can be set up in advance). Two connections
are drawn only when they are real: the line from the CV section goes to Wavefold or to the Sawtooth, and a dashed line
shows where the Signal Router sends the FM input.

## What it does

**The oscillator.** One triangle core per voice; every other wave is made from that triangle, so they stay locked to it.

- **Coarse** (±48 semitones) and **Fine** (±1 semitone). The notes played are the module's 1V/Oct input. Pitch bend ±2.
- **LFO switch**: 7 octaves down, never faster than 220 Hz. The value beside Coarse then shows Hz.
- **Square**, **Triangle**, **Sine**, and the **Sawtooth** with **Split**: 0% is a plain saw, 50% a half-height saw at
  double speed, 100% a saw shifted by half a cycle.
- **Wavefold**: the triangle, folded. At the bottom of the fader it is the plain triangle; near the top it is up to
  1.4 times as loud.

**FM.** **Depth** (up to 5 times the note's frequency each way), **AC** (any steady offset is removed) or **DC** (kept,
so it moves the pitch), **Trad** (the frequency stops at 0 Hz) or **Thru-zero** (it passes 0 and the core runs
backwards). While the FM input is below zero the sawtooth is turned over, even with Depth at 0.

**Sync.** **Hard sync** puts the triangle back to its middle; **Up** then rises, **Down** then falls, **Follow** goes on
as it was. **Soft sync** turns the triangle round where it is. **Reverse** does the same by hand, once per press.

**CV and Router.** **CV Amount** sets how much of the CV input moves the Wavefold fader or Split. A negative signal
silences the Wavefold output while the fader is below 90%. The **Router** sends the FM input on to hard sync (its
positive half, squared up) or to CV; patching a lead into To Sync or To CV replaces that feed.

**Sources for the patch bay.**

- **Source oscillator**: a small second oscillator that is never heard by itself. **Ratio** (0.25 to 16 times the
  note), **Fine**, four waves, and **Keys** (off: it stays at MIDI note 48 times the ratio).
- **Side chain**: Logic's Side Chain menu (top of the plugin window), with **Gain** up to +24 dB.
- **LFO**: one for all voices, 0.02 to 30 Hz, six shapes.
- Each voice's **envelope** and **velocity**, the **mod wheel**, **aftertouch**, and the voice's **own five outputs**.

**Added because a plugin needs them.** The five levels, **Voices** (Mono or 2 to 8; 4 on first load), **Glide**, an
ADSR **envelope**, **Velocity**, **Env / Drone** (Drone: always sounding at the last note, one voice, like the
module), **Volume**, **Pitch Snap** (Off / Semitones / Steps), **Scale** (Off + 28) and **Key** (all Off on first
load), and **Quality**.

**First load**: Sine 60% and Wavefold 75% with the fader at 35%, the Source oscillator patched into FM with Depth at
0. The Sawtooth starts at 0% on purpose: with the Source patched into FM, the saw is turned over by it even with Depth
at 0, which makes an odd first sound.

## Presets

Choose them from the Preset menu on the panel. The first seven after Init remake the patch examples on pages 22 to 28
of the module's manual, without the filter, which TZULATOR does not have.

| Preset | What it is |
|---|---|
| Init | Every control at its default |
| East Coast Voice | Manual: the sawtooth, opened by the envelope |
| Traditional FM | Manual: a second sine on FM, Trad |
| Through-Zero FM | Manual: the same patch with Thru-zero, to compare |
| Saw Polarity | Manual: an LFO in the FM input turns the saw over |
| TZ Origami | Manual: FM that also moves the wavefolder through the Router |
| Feedback Seagulls | Manual: the oscillator patched back into itself |
| Chug-Chug | Manual: a low square on FM and, through the Router, on hard sync |
| Split Octave Lead | The LFO moves the saw's Split; Mono with glide |
| Zero Bell | Inharmonic through-zero FM, struck |
| Fold Bass | The envelope pushes the wavefolder; Mono |
| Sync Sweep | Hard sync with a slowly moving Split |
| Turning Organ | Soft sync from an oscillator a fifth up |
| Folding Tide | **Drone**: sounds at once and keeps sounding; very slow folding |

A preset sets every control that makes the sound. It **never changes Pitch Snap, Scale, Key or Quality**, and none of
them needs the side chain. They are level matched: one note (C4, velocity 100) is within 1.5 dB of Init. Feedback
Seagulls feeds on itself, so its loudness changes more than the others' from note to note. The chosen preset is saved
with the project.

## How the module maps to the plugin

| neóni | TZULATOR |
|---|---|
| Coarse, Fine, LFO switch | the same |
| 1V/Oct input | the notes played |
| Square, Saw, Triangle, Sine, Wavefold outputs | the five levels |
| Split | Split |
| Wavefold fader | Wavefold fader |
| FM input, FM attenuator | To FM row, Depth |
| AC/DC, Trad/T-Z switches | the same |
| Signal Router | Router: Sync / Off / CV |
| Hard sync input and direction switch | To Sync row, Up / Follow / Down |
| Soft sync input and Charge Direction button | To Soft row, Reverse |
| CV input, attenuator, Wavefold/Split switch | To CV row, CV Amount, Goes to |

Where the manual says nothing, these are best guesses, judged by ear: FM depth and its curve; the AC corner (5 Hz);
DC with Thru-zero and nothing patched raises the pitch by up to an octave; Up and Down mean the way the triangle really
moves, also while the core runs backwards; the Router takes the FM input after the AC / DC switch; the amount of
folding; full CV moves the fader by 90% of its travel (which makes the manual's 90% rule come out).

## CPU and the Quality menu

**Quality** (2x / **4x** on first load / 8x heavy): everything runs at that multiple of the project's sample rate, with
band-limited waveforms, and is brought back down with one steep filter for all voices together. Changing it while
playing fades out and in.

The engine test measures the heaviest set-up on the GitHub machine (48 kHz, % of one core) and **fails the build** if
4 voices at 4x go over 12%, 8 voices at 4x over 22%, or 8 voices at 8x over 45%. A voice whose release has finished
costs nothing. The measured numbers are written on each Actions run (ENGINE-CPU).

## How it is built and checked

Every push runs the **Build TZULATOR** workflow (GitHub Actions). Nothing is compiled on a Mac at home.

1. **Engine self-test** (Linux): tracking; every wave and Split position; the wavefolder and CV; through-zero running
   backwards; AC removing an offset; each hard sync direction and soft sync; every patch source; aliasing per wave, FM
   depth, sync and Quality; switches do not click; voices, Mono, Drone, Glide; the first-load sound; heavy random
   automation; CPU limits; the presets (levels, peaks, never touching Pitch Snap, Scale, Key or Quality).
2. **Plugin-layer check** (`TzulatorCheck`, Linux, no host): the control list against `check/golden/layout-0.1.0.txt`;
   saved projects; the presets and the Preset menu; Quality; MIDI timing, bend, wheel, aftertouch and the side chain;
   the panel at every zoom (the title between its ornaments, measured in the drawn pixels), every text fits and
   touches nothing, no controls overlap, the dimming, the patch lamps, fader, button and menus; the stored artwork is
   used and the live update costs much less than drawing the whole panel; heavy automation. The run uploads
   **panel-pictures**.
3. **macOS build**: AU and VST3, universal (Apple Silicon and Intel), ad-hoc signed, Apple's **auval** and
   **pluginval** (strictness 5, AU and VST3). Either one failing makes the build red. Then the package with the shared
   installer (checked byte-identical) and INSTALL.txt.

## Reused code (all from particledots repos)

- From **TESALATOR**: the repo layout, the workflow, the check program, the panel's drawing method and its controls,
  the patch bay, the Source oscillator, LFO, side chain, voices, glide, preset system and installer.
- From **COMPLICATOR**: the through-zero FM formula, the triangle wavefolder and its anti-aliasing, Pitch Snap / Scale /
  Key, the ADSR, the band-limiting and the down-filter.
- From **TONALATOR**: the idea of the core's running position and the smoothed hard sync reset.
- From **Anamnesis 0.3.1** (through TESALATOR): `Style.h` (colours, fonts, lamp), unchanged except names, panel size
  and title.
- **New**: the oscillator itself (sync directions, reversing soft sync, Split, saw polarity), AC coupling, the Router,
  CV with its muting, the Wavefold fader, the Reverse button, the core lamps and the panel layout.

## Folders

| Folder | What it is |
|---|---|
| `engine/` | The audio engine and the presets. Plain C++, no plugin code. Reusable for later plugins. |
| `plugin/` | The plugin wrapper: what Logic sees, the list of controls (`Parameters`), and the panel. |
| `check/` | `TzulatorCheck`: tests the plugin layer without a host, and its stored references (`golden/`). |
| `tools/install/` | The same installer as the other particledots plugins (unchanged). |
| `.github/workflows/` | The automatic build. |

## Getting the plugin

1. Open the **Actions** tab of this repo and click the latest **Build TZULATOR** run.
2. At the bottom, under **Artifacts**, download **TZULATOR-macOS** and unzip it (twice: the download is a zip
   containing `TZULATOR-macOS.zip`).
3. In Terminal, once, clear the download block: `xattr -dr com.apple.quarantine ~/Downloads/TZULATOR-macOS/*`
4. Double-click `Install-Unofficial-Plugin.command`. It asks for your Mac password once and installs the AU.
5. Restart Logic. It is an instrument: **AU Instruments > particledots > TZULATOR**.

## Notes

- Universal binary (Apple Silicon and Intel), macOS 11 or newer, signed ad-hoc. Test machines: M4 Mac mini (macOS
  Tahoe, Logic Pro 11.2.2) and an Intel Mac (macOS 12.7.8, Logic Pro 10.7.8).
- Fixed identifiers (never to be changed): name TZULATOR, bundle id `com.particledots.tzulator`, manufacturer code
  `Pdot`, plugin code `Tzul`, AU type instrument (`aumu`). Internal name `Tzulator`.
- The 42 controls are fixed from 0.1.0; new ones can only be added at the end.
- Double-click a knob or the fader to return it to its default; hold Shift while dragging for finer moves.

## Plan

1. **Milestone 1 (0.1.0)**: everything above, with the complete control list and the factory presets. Tested in Logic:
   works. No further milestone is planned.

## Later (ideas, not built unless asked)

- A filter.
- Separate outputs for each of the five waves.
- LFO tempo sync.
- Patching the voice's own outputs into the two syncs.

## Test results

**0.1.0, 2026-12-09: works.** Tested in Logic on the build of commit dfc9bd6 (Actions run 48428095703). The test list
asked for it on both the M4 Mac mini and the Intel Mac. Reported:

1. Install, loading and the first note.
2. Presets: no issues with the sound on any of them.
3. Through-zero stays close to the note while Trad drifts sharp, as described.
4. Sync Sweep: Coarse and Up / Follow / Down work. Reverse: on a plain note only a click, which is expected (the tone
   after it is the same); checked again as described below and reported working.
5. Switching Quality, AC / DC and Trad / Thru-zero with a chord held: no dropouts, everything works.
6. Side chain.
7. Resizing; save and reopen.

**Reverse**, for later: it turns the triangle round once, so on a steady note it only clicks. It changes the tone when
FM is running (try Through-Zero FM and click it several times on a held note).
