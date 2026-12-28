# PITCH3000

**English** · [Русский](README.ru.md)

I like the pitch shifter in the [TONE3000](https://www.tone3000.com) plugin, but so far I haven't been able to find a suitable sound in it, and it lacks flexibility. In other plugins where I like the sound, I don't like the pitch shifter. The solution was simple and obvious, and thanks to GigaChat Reason for the implementation.

I added PEDAL for making all sorts of screeches and kept TONE in case the result of the plugin gets hard to handle.

![](pitch3000-0.3.0-main.webp)

> A minimal pitch-shifter + noise-gate audio plugin (VST3, CLAP) for guitar
rigs. It is the input stage of TONE3000 — noise gate,
polyphonic pitch shifter and three-band tone stack — with NAM/IR processing, the
tone catalog and all networking removed. Put it before another guitar plugin to
transpose or sweep the instrument before it is processed.

## Build

Prerequisites: CMake 3.22+, git, a C++20 compiler and the usual JUCE Linux
development packages. JUCE 9.0.7 and clap-juce-extensions are fetched by CPM
into `libs/` on first configure.

```sh
cmake -B build -S minimal -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

Artifacts land in `build/PITCH3000_artefacts/Release/` (VST3, CLAP).

## License

MIT. TONE3000 is Copyright (c) 2026 TONE3000; see `LICENSE`.
