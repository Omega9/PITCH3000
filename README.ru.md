# PITCH3000

[English](README.md) · **Русский**

Минималистичный аудиоплагин с pitch shifter и noise gate (VST3, CLAP,
Standalone) для гитарных трактов. Это входной каскад TONE3000 — входной
усилитель, noise gate, полифонический pitch shifter, трёхполосный темброблок
и выходной усилитель — из которого убраны обработка NAM/IR, каталог тонов и
вся работа с сетью. Поставьте плагин перед другим гитарным плагином, чтобы
транспонировать инструмент или сдвигать высоту до обработки.

![](screenshot.webp)

TONE3000 подключён как git-сабмодуль (`external/tone3000`), закреплённый на
известном коммите: DSP (`NoiseGate.h`, `PitchShift.cpp`, `MidiMapper.cpp`) и
UI-примитивы (`Knob`, тема, шрифты) собираются напрямую из сабмодуля, поэтому
исправления из upstream приходят вместе с обновлением указателя сабмодуля.
Собственный код PITCH3000 находится в `minimal/`.

## Пресеты

Пресеты — обычные читаемые XML-файлы (`*.p3kpreset`) в пользовательской папке
`PITCH3000/Presets` (JUCE `userApplicationDataDirectory`); порядок списка
хранится рядом в `order.json`. Встроенный пресет **Default** включает GATE и
PITCH со всеми параметрами по умолчанию; пользовательские пресеты сохраняются
из панели пресетов в шапке (`‹ имя ▾ ›`, Save, New). New сохраняет копию
текущих настроек под новым именем. Пресеты также доступны как программы хоста
(VST3/CLAP), поэтому смена программ в DAW и MIDI program change сообщения
переключают их.

## Обновление из TONE3000

```sh
git submodule update --remote external/tone3000
# пересоберите; если изменились якоря патча окна 10 мс для PitchShift,
# обновите их в minimal/CMakeLists.txt
git add external/tone3000 && git commit -m "Update TONE3000"
```

Окно буфера 10 мс (заявленная задержка 6 мс) добавляется на этапе конфигурации
перезаписью `PitchShift.h` в каталог сборки; сам сабмодуль никогда не
изменяется.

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
