<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Changelog

## 2.0.0

A new audio engine, a new interface and everything needed to run a show.

### Engine

- Real-time engine: fades and armed starts happen in the audio thread, sample
  accurate; levels, pan and master are smoothed; a limiter on every output.
- Asynchronous loading with a decoded-audio cache: changing presets no longer
  stops the audio, and channels that keep their track keep playing.
- Native JACK and PipeWire (through `pipewire-jack`), selectable block size.
- Up to eight stereo outputs (MAIN, AUX and OUT 3–8) on the channel pairs of a
  multichannel card or of a second device. An output without a destination
  plays through MAIN.
- Constant-power pan law (projects from 1.0 keep the old balance law).
- Loudness measurement (LUFS) and optional normalisation per track.

### Show

- Cue list with GO, standby, BACK, multi-channel cues, fades to a level, waits,
  auto-continue and follow, notes, rehearsal from any cue and a printable cue
  sheet (PDF or CSV).
- Show mode: editing is locked during the performance, transport and faders keep
  working, and a double GO is ignored.
- Mute, solo and PFL on every channel; undo and redo for every edit.
- OSC and MIDI control with learn and fader pick-up.
- Support for a USB control surface (Raspberry Pi Pico) with a display and an LED
  per channel, groups of eight channels, pick-up, long presses, calibration and
  a control map with learn, plus the `luma-console-sim` simulator.

### Projects

- Project packages (`.lumapkg`): a whole show with all its tracks in one file.
- Autosave every 30 seconds and recovery after an unexpected exit.
- Missing tracks are reported and can be relocated one by one or from a folder.
- Projects from Luma 1.0 open unchanged; delay and distortion, removed in 2.0,
  are reported.

### Interface

- New interface: channel strips, a panel for the selected channel, library with
  tags and preview, presets bar, show clock, light and dark themes.
- Configurable keyboard shortcuts, including a full show without the mouse.
- New website and user manual in seven languages, with installation
  instructions for every package.

### Removed

- Delay and distortion effects.
- Two-row grid and compact channel modes.

## 1.0.0

First public release.
