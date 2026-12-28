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
    const double ph = 2.0 * M_PI * freq * static_cast<double>(i) / sr;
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
        const double ph = 2.0 * M_PI * freq * static_cast<double>(pos + i) / sr;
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
  editor.setSize(680, 660);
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
    Pitch3000Editor editor(proc);
    const juce::File outDir(argv[2]);
    const bool mainOk = writeEditorShot(editor, outDir.getChildFile("pitch3000-main.png"));
    bool midiOk = false;
    proc.midiMapper.setCcMapping("gateThreshold", 7);
    proc.midiMapper.setCcMapping("pitchEnabled", 21);
    proc.midiMapper.setCcMapping("pitchMix", 74);
    proc.midiMapper.startLearn("gateHold");
    if (auto* midi = findButtonByText(editor, "MIDI")) {
      if (midi->onClick) midi->onClick();
      midiOk = writeEditorShot(editor, outDir.getChildFile("pitch3000-midi.png"));
    }
    std::printf("shots: main=%s midi=%s\n", mainOk ? "ok" : "FAIL", midiOk ? "ok" : "FAIL");
    return mainOk && midiOk ? 0 : 1;
  }
  const double sr = 48000.0;
  const int block = 512;

  // ---- Parameters, windows, latency --------------------------------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);

    check(proc.getLatencySamples() == 0, "latency is 0 while pitch is off");

    auto* win = dynamic_cast<juce::AudioParameterChoice*>(proc.parameters.getParameter("pitchWindow"));
    check(win != nullptr && win->choices.size() == 5, "pitchWindow exposes five choices");
    if (win != nullptr) {
      check(win->choices[0] == "10 ms" && win->choices[1] == "20 ms" &&
                win->choices[2] == "30 ms" && win->choices[3] == "40 ms" &&
                win->choices[4] == "60 ms",
            "window choices are 10/20/30/40/60 ms");
      check(win->getIndex() == 2, "default window is 30 ms");
    }

    setNorm(proc, "pitchEnabled", 1.0f);
    check(proc.getLatencySamples() == 768, "pitch on at 30 ms reports 768 samples (16 ms)");
    setNorm(proc, "pitchWindow", 0.0f);
    check(proc.getLatencySamples() == 288, "10 ms window reports 288 samples (6 ms)");
    setNorm(proc, "pitchWindow", 0.25f);
    std::printf("  window norm=0.25 -> latency=%d index=%d\n", proc.getLatencySamples(),
                static_cast<int>(std::lround(proc.parameters.getRawParameterValue("pitchWindow")->load())));
    check(proc.getLatencySamples() == 528, "20 ms window reports 528 samples (11 ms)");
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
    check(getReal(proc, "inputLevel") == 0.5f && getReal(proc, "outputLevel") == 0.5f,
          "input/output gains default to unity (0.5)");
  }

  // ---- Pitch shifter: +12 semitones moves 440 Hz to 880 Hz ----------------
  {
    Pitch3000Processor proc;
    proc.setPlayConfigDetails(2, 2, sr, block);
    proc.prepareToPlay(sr, block);
    setNorm(proc, "toneEqEnabled", 0.0f);
    setNorm(proc, "gateEnabled", 0.0f);
    setNorm(proc, "pitchEnabled", 1.0f);
    setNorm(proc, "pitchWindow", 0.5f);  // 30 ms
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

  std::printf(failures == 0 ? "ALL PASS\n" : "%d FAILURE(S)\n", failures);
  return failures == 0 ? 0 : 1;
}
