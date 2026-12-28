# PITCH3000

[English](README.md) · **Русский**

Мне нравится pitch shifter в плагине [TONE3000](https://www.tone3000.com), но я пока не смог найти в нём подходящий звук и не хватает гибкости. В других плагинах, где звук меня устраивает, мне не нравится pitch shifter. Решение было простым и очевидным, а за исполнение спасибо GigaChat Reason.

![](screenshot_v0.2.webp)

> Минималистичный аудиоплагин с pitch shifter и noise gate (VST3, CLAP,
Standalone) для гитарных трактов. Это входной каскад TONE3000 — входной
усилитель, noise gate, полифонический pitch shifter, трёхполосный темброблок
и выходной усилитель — из которого убраны обработка NAM/IR, каталог тонов и
вся работа с сетью. Поставьте плагин перед другим гитарным плагином, чтобы
транспонировать инструмент или сдвигать высоту до обработки.

## Сборка

Требования: CMake 3.22+, git, компилятор C++20 и обычные пакеты для разработки
под JUCE на Linux. JUCE 9.0.7 и clap-juce-extensions скачиваются через CPM в
`libs/` при первой конфигурации.

```sh
cmake -B build -S minimal -DCMAKE_BUILD_TYPE=Release
cmake --build build -j 8
```

Артефакты появляются в `build/PITCH3000_artefacts/Release/` (VST3, CLAP,
Standalone).

## Лицензия

MIT. TONE3000 — Copyright (c) 2026 TONE3000; см. `LICENSE`.
