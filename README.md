# PITCH3000

**English** · [Русский](README.ru.md)

A minimal pitch-shifter + noise-gate audio plugin (VST3, CLAP, Standalone) for
guitar rigs. It is the input stage of TONE3000 — input gain, noise gate,
polyphonic pitch shifter, three-band tone stack and output gain — with NAM/IR
processing, the tone catalog and all networking removed. Put it before another
guitar plugin to transpose or sweep the instrument before it is processed.

![](screenshot.webp)

TONE3000 is included as a git submodule (`external/tone3000`) pinned to a known
commit: the DSP (`NoiseGate.h`, `PitchShift.cpp`, `MidiMapper.cpp`) and the UI
primitives (`Knob`, theme, fonts) are built directly from the submodule, so
upstream fixes arrive by updating the submodule pointer. PITCH3000's own code
lives in `minimal/`.

## Presets

Presets are plain readable XML files (`*.p3kpreset`) in the user's
`PITCH3000/Presets` folder (JUCE `userApplicationDataDirectory`), with the list
order kept in `order.json` next to them. The built-in **Default** preset loads
GATE and PITCH enabled with every parameter at its default; user presets are
saved from the header preset bar (`‹ name ▾ ›`, Save, New). New saves a copy
of the current settings under a new name. Presets are also exposed as host
programs (VST3/CLAP), so DAW program changes and MIDI program change messages
switch them.

## Updates from TONE3000

```sh
git submodule update --remote external/tone3000
# rebuild; if the PitchShift 10 ms window patch anchors changed, update them in
# minimal/CMakeLists.txt
git add external/tone3000 && git commit -m "Update TONE3000"
```

The 10 ms buffer window (6 ms reported latency) is added at configure time by
rewriting `PitchShift.h` into the build directory; the submodule itself is never
modified.

## Build

Prerequisites: CMake 3.22+, git, C++20 compiler and the usual JUCE Linux
development packages. JUCE 9.0.7 and clap-juce-extensions are fetched by CPM
into `libs/` on first configure.

```sh
cmake -B build -S minimal -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

Artifacts land in `build/PITCH3000_artefacts/Release/` (VST3, CLAP,
Standalone).

## License

MIT. TONE3000 is Copyright (c) 2026 TONE3000; see `LICENSE`.
