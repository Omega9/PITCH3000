// Console smoke test for the PITCH3000 DSP, parameter and MIDI/state wiring.
// Built only with -DP3K_BUILD_SMOKE_TEST=ON:
//   cmake -B build -S minimal -DCMAKE_BUILD_TYPE=Release -DP3K_BUILD_SMOKE_TEST=ON
//   cmake --build build --target P3KSmokeTest
//   ./build/P3KSmokeTest_artefacts/Release/P3KSmokeTest
#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "Editor.h"
#include "Pitch3000Processor.h"

namespace {

int failures = 0;

void check(bool ok, const char* what) {
  std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

void setNorm(Pitch3000Processor& p, const char* id, float n) {
  if (auto* prm = p.parameters.getParameter(id)) prm->setValueNotifyingHost(n);
}

void setReal(Pitch3000Processor& p, const char* id, float real) {
  if (auto* prm = p.parameters.getParameter(id))
    prm->setValueNotifyingHost(prm->convertTo0to1(real));
}

float getReal(Pitch3000Processor& p, const char* id) {
  if (auto* prm = p.parameters.getParameter(id)) return prm->convertFrom0to1(prm->getValue());
  return 0.0f;
}

bool getBool(Pitch3000Processor& p, const char* id) {
  if (auto* prm = p.parameters.getParameter(id)) return prm->getValue() >= 0.5f;
  return false;
}

double magAt(const std::vector<float>& x, double sr, double freq) {
  double re = 0.0, im = 0.0;
  for (size_t i = 0; i < x.size(); ++i) {
    const double ph = 2.0 * juce::MathConstants<double>::pi * freq * static_cast<double>(i) / sr;
    re += x[i] * std::cos(ph);
    im -= x[i] * std::sin(ph);
  }
  return std::sqrt(re * re + im * im) / static_cast<double>(x.size());
}

double rms(const std::vector<float>& x) {
  double s = 0.0;
  for (float v : x) s += static_cast<double>(v) * v;
  return x.empty() ? 0.0 : std::sqrt(s / static_cast<double>(x.size()));
}

// Process `blocks` blocks of a sine at `freq` Hz and `amplitude`, returning
// the left channel samples after `skipSamples` input samples.
std::vector<float> runSine(Pitch3000Processor& proc, double sr, int blockSize, double freq,
                           double amplitude, int totalSamples, int skipSamples) {
  std::vector<float> out;
  juce::AudioBuffer<float> buffer(2, blockSize);
  int pos = 0;
  while (pos < totalSamples) {
    const int n = juce::jmin(blockSize, totalSamples - pos);
    buffer.setSize(2, n, false, false, true);
    for (int ch = 0; ch < 2; ++ch)
      for (int i = 0; i < n; ++i) {
        const double ph = 2.0 * juce::MathConstants<double>::pi * freq * static_cast<double>(pos + i) / sr;
        buffer.setSample(ch, i, static_cast<float>(amplitude * std::sin(ph)));
      }
    juce::MidiBuffer midi;
    proc.processBlock(buffer, midi);
    for (int i = 0; i < n; ++i)
      if (pos + i >= skipSamples) out.push_back(buffer.getSample(0, i));
    pos += n;
  }
  return out;
}

bool writeEditorShot(Pitch3000Editor& editor, const juce::File& file) {
  editor.setSize(520, 772);
  editor.resized();
  juce::Image image(juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);
  {
    juce::Graphics g(image);
    editor.paintEntireComponent(g, true);
  }
  if (file.existsAsFile()) file.deleteFile();
  juce::FileOutputStream out(file);
  if (!out.openedOk()) return false;
  juce::PNGImageFormat png;
  return png.writeImageToStream(image, out);
}

juce::Button* findButtonByText(juce::Component& root, const juce::String& text) {
  for (auto* child : root.getChildren()) {
    if (auto* b = dynamic_cast<juce::Button*>(child))
      if (b->getButtonText() == text) return b;
    if (auto* found = findButtonByText(*child, text)) return found;
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  juce::ScopedJuceInitialiser_GUI init;
  if (argc >= 3 && std::strcmp(argv[1], "--shot") == 0) {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, 48000.0, 512);
    proc.prepareToPlay(48000.0, 512);
    const juce::File outDir(argv[2]);
    const juce::File presetDir = outDir.getChildFile("presets-test");
    presetDir.deleteRecursively();
    proc.setPresetStoreDirectoryForTesting(presetDir);
    Pitch3000Editor editor(proc);
    const bool mainOk = writeEditorShot(editor, outDir.getChildFile("pitch3000-main.png"));

    setReal(proc, "pitchSemitones", -3.0f);
    proc.savePresetAs("Lead Tone");
    setReal(proc, "pitchSemitones", 0.0f);
    setReal(proc, "gateThreshold", -50.0f);
    proc.savePresetAs("Clean");
    bool presetsOk = false;
    if (auto* presetButton = findButtonByText(editor, "Preset")) {
      if (presetButton->onClick) presetButton->onClick();
      presetsOk = writeEditorShot(editor, outDir.getChildFile("pitch3000-presets.png"));
      if (presetButton->onClick) presetButton->onClick();  // close the presets page
    }
    bool midiOk = false;
    proc.midiMapper.setCcMapping("gateThreshold", 7);
    proc.midiMapper.setCcMapping("pitchEnabled", 21);
    proc.midiMapper.setCcMapping("pitchMix", 74);
    proc.midiMapper.startLearn("gateHold");
    if (auto* midi = findButtonByText(editor, "MIDI")) {
      if (midi->onClick) midi->onClick();
      midiOk = writeEditorShot(editor, outDir.getChildFile("pitch3000-midi.png"));
    }
    std::printf("shots: main=%s presets=%s midi=%s\n", mainOk ? "ok" : "FAIL",
                presetsOk ? "ok" : "FAIL", midiOk ? "ok" : "FAIL");
    return mainOk && presetsOk && midiOk ? 0 : 1;
  }
  const double sr = 48000.0;
  const int block = 512;

  // ---- Parameters, windows, latency --------------------------------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);

    check(proc.getLatencySamples() == 768,
          "Default preset: pitch on at 30 ms reports 768 samples (16 ms)");
    check(getBool(proc, "gateEnabled") && getBool(proc, "pitchEnabled"),
          "Default preset has GATE and PITCH enabled");
    check(proc.activePresetId() == "default" && proc.activePresetName() == "Default",
          "fresh instance starts on the Default preset");

    auto* win = dynamic_cast<juce::AudioParameterChoice*>(proc.parameters.getParameter("pitchWindow"));
    check(win != nullptr && win->choices.size() == 4, "pitchWindow exposes four choices");
    if (win != nullptr) {
      check(win->choices[0] == "20 ms" && win->choices[1] == "30 ms" &&
                win->choices[2] == "40 ms" && win->choices[3] == "60 ms",
            "window choices are 20/30/40/60 ms (10 ms removed)");
      check(win->getIndex() == 1, "default window is 30 ms");
    }

    setNorm(proc, "pitchEnabled", 0.0f);
    check(proc.getLatencySamples() == 0, "latency is 0 while pitch is off");
    setNorm(proc, "pitchEnabled", 1.0f);
    check(proc.getLatencySamples() == 768, "pitch on at 30 ms reports 768 samples (16 ms)");
    setNorm(proc, "pitchWindow", 0.0f);
    check(proc.getLatencySamples() == 528, "20 ms window reports 528 samples (11 ms)");
    setNorm(proc, "pitchWindow", 1.0f);
    check(proc.getLatencySamples() == 1488, "60 ms window reports 1488 samples (31 ms)");
    setNorm(proc, "pitchEnabled", 0.0f);
    check(proc.getLatencySamples() == 0, "latency returns to 0 when pitch is off");

    // Parameter ids and defaults mirrored from TONE3000.
    check(getReal(proc, "gateThreshold") == -80.0f, "gateThreshold default -80 dB");
    check(getReal(proc, "gateRelease") == 50.0f, "gateRelease default 50 ms");
    check(getReal(proc, "gateHold") == 20.0f, "gateHold default 20 ms");
    check(getReal(proc, "gateRange") == 80.0f, "gateRange default 80 dB");
    check(getReal(proc, "toneBass") == 5.0f && getReal(proc, "toneMid") == 5.0f &&
              getReal(proc, "toneTreble") == 5.0f,
          "tone stack defaults flat (5/5/5)");
    check(proc.parameters.getParameter("inputLevel") == nullptr &&
              proc.parameters.getParameter("outputLevel") == nullptr,
          "Input and Output parameters removed");

    // PEDAL defaults and latency: the window is shared with PITCH and the
    // latency stays reported while PEDAL can turn the shifter on.
    check(!getBool(proc, "pedalEnabled"), "PEDAL is off by default");
    check(std::abs(getReal(proc, "pedalSemitones")) < 0.01f &&
              std::abs(getReal(proc, "pedalMix") - 1.0f) < 0.01f &&
              std::abs(getReal(proc, "pedalTonality") - 20000.0f) < 0.5f &&
              getBool(proc, "pedalStep"),
          "PEDAL defaults match PITCH (0 st, 100% mix, tonality off, STEP on)");
    check(std::abs(getReal(proc, "pedalCc") - 4.0f) < 0.01f,
          "PEDAL default CC is 4 (Foot Pedal)");
    setNorm(proc, "pitchWindow", 1.0f / 3.0f);  // back to 30 ms
    setNorm(proc, "pitchEnabled", 0.0f);
    check(proc.getLatencySamples() == 0, "latency 0 with both PITCH and PEDAL off");
    setNorm(proc, "pedalEnabled", 1.0f);
    check(proc.getLatencySamples() == 768,
          "PEDAL on keeps the shared 30 ms window latency (768 samples)");
    setNorm(proc, "pedalEnabled", 0.0f);
    check(proc.getLatencySamples() == 0, "latency returns to 0 again");
  }

  // ---- Pitch shifter: +12 semitones moves 440 Hz to 880 Hz ----------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "toneEqEnabled", 0.0f);
    setNorm(proc, "gateEnabled", 0.0f);
    setNorm(proc, "pitchEnabled", 1.0f);
    setNorm(proc, "pitchWindow", 1.0f / 3.0f);  // 30 ms (choice index 1 of 4)
    setReal(proc, "pitchSemitones", 12.0f);
    setNorm(proc, "pitchMix", 1.0f);

    const auto out = runSine(proc, sr, block, 440.0, 0.2, static_cast<int>(sr * 2.5),
                             static_cast<int>(sr * 1.2));
    const double m440 = magAt(out, sr, 440.0);
    const double m880 = magAt(out, sr, 880.0);
    std::printf("  pitch: |440|=%.4f |880|=%.4f\n", m440, m880);
    check(m880 > m440 * 3.0 && m880 > 0.02, "pitch +12 shifts 440 Hz sine to 880 Hz");

    // STEP on with semitones at +7 must stay at 7; stepping off allows 7.5.
    setNorm(proc, "pitchStep", 1.0f);
    setReal(proc, "pitchSemitones", 7.5f);
    const auto outStep = runSine(proc, sr, block, 440.0, 0.2, static_cast<int>(sr * 2.0),
                                 static_cast<int>(sr * 1.0));
    const double m749 = magAt(outStep, sr, 440.0 * std::pow(2.0, 7.0 / 12.0));
    const double m770 = magAt(outStep, sr, 440.0 * std::pow(2.0, 8.0 / 12.0));
    std::printf("  step on: |7st|=%.4f |8st|=%.4f\n", m749, m770);
    check(m770 > m749 * 3.0, "STEP on rounds +7.5 st to +8 st");
  }

  // ---- PEDAL: CC threshold, override and self-enabling shifter ------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "toneEqEnabled", 0.0f);
    setNorm(proc, "gateEnabled", 0.0f);
    setNorm(proc, "pitchEnabled", 0.0f);
    setNorm(proc, "pitchWindow", 1.0f / 3.0f);  // 30 ms
    setReal(proc, "pedalSemitones", 12.0f);
    setNorm(proc, "pedalStep", 1.0f);
    setNorm(proc, "pedalMix", 1.0f);
    setNorm(proc, "pedalEnabled", 1.0f);

    juce::AudioBuffer<float> one(2, block);
    one.clear();
    juce::MidiBuffer ccOn;
    ccOn.addEvent(juce::MidiMessage::controllerEvent(1, 4, 127), 0);
    proc.processBlock(one, ccOn);
    check(proc.isPedalActive(), "CC 4 >= 64 makes PEDAL active");
    const auto pedalOut = runSine(proc, sr, block, 440.0, 0.2, static_cast<int>(sr * 2.5),
                                  static_cast<int>(sr * 1.2));
    const double p440 = magAt(pedalOut, sr, 440.0);
    const double p880 = magAt(pedalOut, sr, 880.0);
    std::printf("  pedal: |440|=%.4f |880|=%.4f\n", p440, p880);
    check(p880 > p440 * 3.0 && p880 > 0.02,
          "PEDAL turns the shifter on and applies its own +12 st while PITCH is off");

    juce::AudioBuffer<float> two(2, block);
    two.clear();
    juce::MidiBuffer ccOff;
    ccOff.addEvent(juce::MidiMessage::controllerEvent(1, 4, 0), 0);
    proc.processBlock(two, ccOff);
    check(!proc.isPedalActive(), "CC 4 < 64 releases PEDAL");
    setNorm(proc, "pitchEnabled", 1.0f);
    setReal(proc, "pitchSemitones", 0.0f);
    setNorm(proc, "pitchMix", 1.0f);
    juce::AudioBuffer<float> three(2, block);
    three.clear();
    juce::MidiBuffer ccOnAgain;
    ccOnAgain.addEvent(juce::MidiMessage::controllerEvent(1, 4, 100), 0);
    proc.processBlock(three, ccOnAgain);
    const auto overrideOut = runSine(proc, sr, block, 440.0, 0.2, static_cast<int>(sr * 2.5),
                                     static_cast<int>(sr * 1.2));
    check(magAt(overrideOut, sr, 880.0) > magAt(overrideOut, sr, 440.0) * 3.0,
          "PEDAL settings replace PITCH settings while held");
    juce::AudioBuffer<float> four(2, block);
    four.clear();
    juce::MidiBuffer ccOffAgain;
    ccOffAgain.addEvent(juce::MidiMessage::controllerEvent(1, 4, 63), 0);
    proc.processBlock(four, ccOffAgain);
    const auto pitchOut = runSine(proc, sr, block, 440.0, 0.2, static_cast<int>(sr * 2.5),
                                  static_cast<int>(sr * 1.2));
    check(magAt(pitchOut, sr, 440.0) > magAt(pitchOut, sr, 880.0) * 3.0,
          "below 64 the PITCH settings return");

    // Learn captures the first CC message and stores it as pedalCc.
    proc.armPedalCcLearn();
    check(proc.isPedalCcLearnArmed(), "Learn arms pedal CC capture");
    juce::AudioBuffer<float> five(2, block);
    five.clear();
    juce::MidiBuffer learnMidi;
    learnMidi.addEvent(juce::MidiMessage::controllerEvent(1, 11, 80), 0);
    proc.processBlock(five, learnMidi);
    check(std::abs(getReal(proc, "pedalCc") - 11.0f) < 0.01f,
          "Learn stores the first following CC as pedalCc");
    check(!proc.isPedalCcLearnArmed(), "Learn disarms after capture");
  }

  // ---- Noise gate: closed on quiet input, open on loud input --------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "toneEqEnabled", 0.0f);
    setNorm(proc, "pitchEnabled", 0.0f);
    setNorm(proc, "gateEnabled", 1.0f);
    setReal(proc, "gateThreshold", -20.0f);
    setReal(proc, "gateRelease", 5.0f);
    setReal(proc, "gateHold", 0.0f);
    setReal(proc, "gateRange", 80.0f);

    const auto quiet = runSine(proc, sr, block, 200.0, 0.001, static_cast<int>(sr * 1.0),
                               static_cast<int>(sr * 0.5));
    const double quietRms = rms(quiet);
    std::printf("  gate quiet output rms=%.8f\n", quietRms);
    check(quietRms < 0.00001, "gate closes on -60 dB input with -20 dB threshold");

    const auto loud = runSine(proc, sr, block, 200.0, 0.5, static_cast<int>(sr * 0.5),
                              static_cast<int>(sr * 0.25));
    const double loudRms = rms(loud);
    std::printf("  gate loud output rms=%.4f (input 0.3536)\n", loudRms);
    check(loudRms > 0.3, "gate opens on loud input");
  }

  // ---- Tone stack: Bass +20 dB lifts an 80 Hz sine ------------------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "pitchEnabled", 0.0f);
    setNorm(proc, "gateEnabled", 0.0f);

    setNorm(proc, "toneEqEnabled", 0.0f);
    const auto flat = runSine(proc, sr, block, 80.0, 0.05, static_cast<int>(sr * 0.5),
                              static_cast<int>(sr * 0.2));
    const double flatRms = rms(flat);
    setNorm(proc, "toneEqEnabled", 1.0f);
    setReal(proc, "toneBass", 10.0f);
    const auto boosted = runSine(proc, sr, block, 80.0, 0.05, static_cast<int>(sr * 0.5),
                                 static_cast<int>(sr * 0.2));
    const double boostedRms = rms(boosted);
    std::printf("  tone: flat=%.4f bass+20=%.4f ratio=%.2f\n", flatRms, boostedRms,
                boostedRms / flatRms);
    check(boostedRms > flatRms * 4.0, "Bass at 10 lifts an 80 Hz sine by about +20 dB");
    setReal(proc, "toneBass", 5.0f);
  }

  // ---- MIDI CC mapping and state save/restore ----------------------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "pitchEnabled", 0.0f);
    proc.midiMapper.setCcMapping("pitchEnabled", 21);
    juce::AudioBuffer<float> buffer(2, block);
    buffer.clear();
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::controllerEvent(1, 21, 127), 0);
    proc.processBlock(buffer, midi);
    check(getBool(proc, "pitchEnabled"), "mapped CC 21 toggles pitchEnabled on");

    setReal(proc, "pitchSemitones", -7.0f);
    juce::MemoryBlock state;
    proc.getStateInformation(state);
    check(state.getSize() > 0, "state serializes to XML");

    Pitch3000Processor restored;
    restored.setPlayConfigDetails(2, 2, sr, block);
    restored.prepareToPlay(sr, block);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    check(std::abs(getReal(restored, "pitchSemitones") - (-7.0f)) < 0.01f,
          "pitchSemitones -7 restored from state");
    check(getBool(restored, "pitchEnabled"), "pitchEnabled restored from state");
    const auto midiState = restored.midiMapper.getState();
    bool foundMapping = false;
    if (auto* obj = midiState.getDynamicObject()) {
      if (const auto* arr = obj->getProperty("mappings").getArray()) {
        for (const auto& m : *arr) {
          if (const auto* mo = m.getDynamicObject()) {
            if (mo->getProperty("targetId").toString() == "pitchEnabled" &&
                static_cast<int>(mo->getProperty("number")) == 21)
              foundMapping = true;
          }
        }
      }
    }
    check(foundMapping, "MIDI mapping restored from state");
  }

  // ---- Presets: store operations, Default, New copy, host programs -------
  {
    const auto tempDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                             .getChildFile("p3k_preset_test_" + juce::Uuid().toString());
    tempDir.deleteRecursively();

    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    proc.setPresetStoreDirectoryForTesting(tempDir);

    check(proc.listPresets().size() == 1 && proc.listPresets()[0].name == "Default",
          "preset store lists built-in Default");
    check(getBool(proc, "gateEnabled") && getBool(proc, "pitchEnabled") &&
              !getBool(proc, "pedalEnabled") &&
              std::abs(getReal(proc, "pedalCc") - 4.0f) < 0.01f,
          "Default preset has GATE/PITCH on and PEDAL off at CC 4");
    check(proc.activePresetId() == "default" && proc.activePresetName() == "Default",
          "starting preset is Default");

    setReal(proc, "gateThreshold", -42.0f);
    setReal(proc, "pitchSemitones", -5.0f);
    check(proc.savePresetAs("Lead Tone"), "save current settings as Lead Tone");
    const auto savedId = proc.activePresetId();
    const auto afterSave = proc.listPresets();
    check(afterSave.size() == 2 && afterSave[0].name == "Default" && afterSave[1].name == "Lead Tone",
          "Lead Tone appears right after Default");
    check(tempDir.getChildFile("Lead Tone.p3kpreset").existsAsFile(),
          "preset file named after sanitised preset name");
    check(!proc.isPresetDirty(), "saving clears the dirty mark");

    setReal(proc, "gateThreshold", -10.0f);
    check(proc.isPresetDirty(), "editing a parameter marks the preset dirty");
    check(proc.loadPreset(savedId), "reload saved preset");
    check(std::abs(getReal(proc, "gateThreshold") - (-42.0f)) < 0.01f &&
              std::abs(getReal(proc, "pitchSemitones") - (-5.0f)) < 0.01f && !proc.isPresetDirty(),
          "loading a preset restores its parameters");

    setReal(proc, "gateThreshold", -30.0f);
    check(proc.savePresetAs("Lead Tone"), "save over existing preset name");
    check(proc.listPresets().size() == 2 && proc.activePresetId() == savedId,
          "overwriting keeps the same id and preset count");
    check(std::abs(getReal(proc, "gateThreshold") - (-30.0f)) < 0.01f, "overwritten value persisted");

    setReal(proc, "pitchSemitones", 7.0f);
    const auto newName = proc.suggestedNewPresetName();
    check(newName == "Preset 1", "New suggests the free name Preset 1");
    check(proc.savePresetAs(newName), "New saves a copy of current settings under a new name");
    const auto afterNew = proc.listPresets();
    check(afterNew.size() == 3 && afterNew.back().name == "Preset 1", "copy added to preset list");
    const auto copyId = proc.activePresetId();
    check(copyId != savedId, "copy becomes the active preset");
    check(std::abs(getReal(proc, "pitchSemitones") - 7.0f) < 0.01f, "copy keeps current settings");

    // PEDAL parameters round-trip through presets.
    setNorm(proc, "pedalEnabled", 1.0f);
    setReal(proc, "pedalSemitones", -5.0f);
    setReal(proc, "pedalCc", 11.0f);
    check(proc.savePresetAs("Pedal Test"), "save preset with PEDAL settings");
    const auto pedalPresetId = proc.activePresetId();
    setNorm(proc, "pedalEnabled", 0.0f);
    setReal(proc, "pedalSemitones", 0.0f);
    setReal(proc, "pedalCc", 4.0f);
    check(proc.loadPreset(pedalPresetId) && getBool(proc, "pedalEnabled") &&
              std::abs(getReal(proc, "pedalSemitones") - (-5.0f)) < 0.01f &&
              std::abs(getReal(proc, "pedalCc") - 11.0f) < 0.01f,
          "PEDAL parameters restored from a preset");
    proc.removePreset(pedalPresetId);
    proc.loadPreset("default");

    check(proc.renamePreset(copyId, "Solo"), "rename Preset 1 to Solo");
    check(proc.listPresets()[2].name == "Solo", "renamed preset appears in list");
    check(tempDir.getChildFile("Solo.p3kpreset").existsAsFile() &&
              !tempDir.getChildFile("Preset 1.p3kpreset").existsAsFile(),
          "rename moves the file to the new name");
    check(proc.movePreset(copyId, -1) && proc.listPresets()[1].name == "Solo",
          "move preset up changes order");
    check(tempDir.getChildFile("order.json").existsAsFile(), "order.json persisted");

    check(!proc.renamePreset("default", "X"), "built-in Default cannot be renamed");
    check(!proc.removePreset("default"), "built-in Default cannot be removed");
    check(proc.savePresetAs("Default") && proc.activePresetName() == "Default 2",
          "saving under a reserved Default name creates Default 2");

    check(proc.removePreset(copyId), "remove a user preset");
    check(proc.listPresets().size() == 3 && !tempDir.getChildFile("Solo.p3kpreset").existsAsFile(),
          "removed preset file is gone");
    check(proc.getNumPrograms() == static_cast<int>(proc.listPresets().size()),
          "host program count matches preset list");
    check(proc.getProgramName(0) == "Default" && proc.getProgramName(1) == "Lead Tone",
          "host program names follow preset order");
    proc.setCurrentProgram(1);
    check(std::abs(getReal(proc, "gateThreshold") - (-30.0f)) < 0.01f,
          "host program change loads the preset at that index");

    juce::MemoryBlock state;
    proc.getStateInformation(state);
    Pitch3000Processor restored;
    restored.setPlayConfigDetails(2, 2, sr, block);
    restored.prepareToPlay(sr, block);
    restored.setPresetStoreDirectoryForTesting(tempDir);
    restored.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    check(restored.activePresetName() == "Lead Tone", "active preset name restored from state");
    check(proc.presetStore.sanitizeStem("a/b:c*d?e\"f<g>h|i") == "a-b-c-d-e-f-g-h-i",
          "sanitizeStem replaces forbidden characters");
    check(proc.presetStore.sanitizeStem("...") == "Preset", "sanitizeStem falls back to Preset");

    // v0.2.0 preset migration: pitchWindow was the 5-way choice
    // (0=10, 1=20, 2=30, 3=40, 4=60 ms); v2 uses 0=20, 1=30, 2=40, 3=60 ms.
    {
      juce::ValueTree old = PresetStore::emptyPreset("old-buffer", "Old Buffer");
      old.setProperty("version", 1, nullptr);
      auto oldParams = old.getChildWithName(PresetStore::kParamsTag);
      oldParams.setProperty("pitchWindow", 2.0, nullptr);  // old index 2 = 30 ms
      oldParams.setProperty("pitchEnabled", 1.0, nullptr);
      check(PresetStore::writePresetFile(tempDir.getChildFile("Old Buffer.p3kpreset"), old),
            "v1 preset written to disk");
      const auto loaded = proc.presetStore.load("old-buffer");
      check(std::abs(static_cast<double>(loaded.getChildWithName(PresetStore::kParamsTag)
                                             .getProperty("pitchWindow")) - 1.0) < 0.01 &&
                static_cast<int>(loaded.getProperty("version", 0)) == PresetStore::kFormatVersion,
            "v1 preset pitchWindow remapped to index 1 (30 ms) and version stamped");
      check(proc.loadPreset("old-buffer"), "v1 preset loads");
      check(std::abs(proc.parameters.getRawParameterValue("pitchWindow")->load() - 1.0f) < 0.01f &&
                proc.getLatencySamples() == 768,
            "v1 preset loads with the 30 ms window and 768-sample latency");
      check(!getBool(proc, "pedalEnabled") &&
                std::abs(getReal(proc, "pedalCc") - 4.0f) < 0.01f,
            "v1 preset loads with PEDAL off at CC 4");
    }

    // v2 preset (pre-PEDAL) gains PEDAL defaults on read and stamps version 3.
    {
      const auto loaded = proc.presetStore.load("default");
      check(static_cast<int>(loaded.getProperty("version", 0)) == PresetStore::kFormatVersion &&
                loaded.getChildWithName(PresetStore::kParamsTag).hasProperty("pedalCc"),
            "current preset format includes PEDAL parameters");
    }

    // v0.2.0 session state migration: pitchWindow normalized 0.5 meant old
    // index 2 (30 ms) on the 5-way choice; it must restore as 30 ms (index 1).
    {
      juce::ValueTree oldRoot("PITCH3000_STATE");
      oldRoot.setProperty("presetId", "default", nullptr);
      oldRoot.setProperty("presetName", "Default", nullptr);
      juce::ValueTree oldParams("PARAMETERS");
      oldParams.setProperty("pitchWindow", 0.5, nullptr);  // old normalized 2/4 = 30 ms
      oldParams.setProperty("pitchEnabled", 1.0, nullptr);
      oldRoot.appendChild(oldParams, nullptr);
      auto xml = oldRoot.createXml();
      juce::MemoryBlock oldState;
      juce::AudioProcessor::copyXmlToBinary(*xml, oldState);
      Pitch3000Processor oldRestored;
      oldRestored.setPlayConfigDetails(2, 2, sr, block);
      oldRestored.prepareToPlay(sr, block);
      oldRestored.setStateInformation(oldState.getData(), static_cast<int>(oldState.getSize()));
      check(std::abs(oldRestored.parameters.getRawParameterValue("pitchWindow")->load() - 1.0f) < 0.01f &&
                oldRestored.getLatencySamples() == 768,
            "v0.2.0 session state migrates pitchWindow 30 ms to the 4-way choice");
      check(!getBool(oldRestored, "pedalEnabled") &&
                std::abs(getReal(oldRestored, "pedalCc") - 4.0f) < 0.01f,
            "pre-PEDAL session state restores PEDAL off at CC 4");
    }

    tempDir.deleteRecursively();
  }

  std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", failures);
  return failures == 0 ? 0 : 1;
}
