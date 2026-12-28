#include "Pitch3000Processor.h"

#include <juce_dsp/juce_dsp.h>

#include <cmath>

#include "Editor.h"

namespace {
// Main-stage level as a linear gain: 0.5 = unity, full range ±24 dB
// (same mapping as TONE3000's faceplate input/output knobs).
float mainStageGain(float level) {
  return juce::Decibels::decibelsToGain((level - 0.5f) * 48.0f);
}

float clampBelowNyquist(double sampleRate, float frequency) {
  return juce::jmin(frequency, static_cast<float>(sampleRate * 0.49));
}
}  // namespace

Pitch3000Processor::Pitch3000Processor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PARAMETERS", createParameterLayout()),
      midiMapper(parameters) {
  pInputLevel = parameters.getRawParameterValue("inputLevel");
  pOutputLevel = parameters.getRawParameterValue("outputLevel");
  pToneBass = parameters.getRawParameterValue("toneBass");
  pToneMid = parameters.getRawParameterValue("toneMid");
  pToneTreble = parameters.getRawParameterValue("toneTreble");
  pToneEqEnabled = parameters.getRawParameterValue("toneEqEnabled");
  pGateEnabled = parameters.getRawParameterValue("gateEnabled");
  pGateThreshold = parameters.getRawParameterValue("gateThreshold");
  pGateRelease = parameters.getRawParameterValue("gateRelease");
  pGateHold = parameters.getRawParameterValue("gateHold");
  pGateRange = parameters.getRawParameterValue("gateRange");
  pPitchEnabled = parameters.getRawParameterValue("pitchEnabled");
  pPitchSemitones = parameters.getRawParameterValue("pitchSemitones");
  pPitchStep = parameters.getRawParameterValue("pitchStep");
  pPitchTonality = parameters.getRawParameterValue("pitchTonality");
  pPitchWindow = parameters.getRawParameterValue("pitchWindow");
  pPitchMix = parameters.getRawParameterValue("pitchMix");

  parameters.addParameterListener("pitchEnabled", this);
  parameters.addParameterListener("pitchWindow", this);

  midiMapper.onChanged = [this] { midiMapBroadcaster.sendChangeMessage(); };
}

juce::AudioProcessorValueTreeState::ParameterLayout Pitch3000Processor::createParameterLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;

  // Normalised 0..1 knobs get the same 1e-4 interval TONE3000 uses, so typed
  // and fine-dragged values are not snapped to a 0.01 grid.
  const auto normParam = [](const char* id, int versionHint, float defaultValue) {
    return std::make_unique<juce::AudioParameterFloat>(
        juce::ParameterID{id, versionHint}, id,
        juce::NormalisableRange<float>(0.0f, 1.0f, 0.0001f), defaultValue);
  };
  const auto wholeUnitText = [](const char* label) {
    return juce::AudioParameterFloatAttributes()
        .withLabel(label)
        .withStringFromValueFunction([](float v, int) { return juce::String(juce::roundToInt(v)); });
  };

  // Input / output gain and the global tone stack (ids, ranges and defaults
  // identical to TONE3000).
  layout.add(normParam("inputLevel", 1, 0.5f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"toneBass", 2}, "toneBass", 0.0f, 10.0f, 5.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"toneMid", 3}, "toneMid", 0.0f, 10.0f, 5.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"toneTreble", 4}, "toneTreble", 0.0f, 10.0f, 5.0f));
  layout.add(normParam("outputLevel", 5, 0.5f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"gateThreshold", 6}, "gateThreshold", -100.0f, 0.0f, -80.0f));
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{"gateEnabled", 10}, "gateEnabled", true));
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{"toneEqEnabled", 11}, "toneEqEnabled", true));

  // Gate advanced controls (real units).
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"gateRelease", 36}, "gateRelease",
      juce::NormalisableRange<float>(
          5.0f, 500.0f,
          [](float start, float end, float norm) { return start * std::pow(end / start, norm); },
          [](float start, float end, float ms) {
            return std::log(ms / start) / std::log(end / start);
          }),
      50.0f, wholeUnitText("ms")));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"gateHold", 37}, "gateHold", 0.0f, 200.0f, 20.0f));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"gateRange", 38}, "gateRange", 20.0f, 80.0f, 80.0f));

  // Pitch shift. The window choices come from PitchShift::kWindowMs, which the
  // build patches to 10/20/30/40/60 ms; the default stays 30 ms.
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{"pitchEnabled", 39}, "pitchEnabled", false));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"pitchSemitones", 40}, "pitchSemitones",
      static_cast<float>(-PitchShift::kSemitoneRange), static_cast<float>(PitchShift::kSemitoneRange),
      0.0f));
  layout.add(std::make_unique<juce::AudioParameterBool>(
      juce::ParameterID{"pitchStep", 41}, "pitchStep", true));
  layout.add(std::make_unique<juce::AudioParameterFloat>(
      juce::ParameterID{"pitchTonality", 42}, "pitchTonality",
      juce::NormalisableRange<float>(
          PitchShift::kTonalityMinHz, PitchShift::kTonalityOffHz,
          [](float start, float end, float norm) { return start * std::pow(end / start, norm); },
          [](float start, float end, float hz) {
            return std::log(hz / start) / std::log(end / start);
          }),
      PitchShift::kTonalityOffHz, wholeUnitText("Hz")));
  juce::StringArray windows;
  for (const int ms : PitchShift::kWindowMs) windows.add(juce::String(ms) + " ms");
  layout.add(std::make_unique<juce::AudioParameterChoice>(
      juce::ParameterID{"pitchWindow", 43}, "pitchWindow", windows,
      static_cast<int>(PitchShift::kDefaultWindow),
      juce::AudioParameterChoiceAttributes().withAutomatable(false)));
  layout.add(normParam("pitchMix", 44, 1.0f));

  return layout;
}

const juce::StringArray& Pitch3000Processor::mappableParameterIds() {
  static const juce::StringArray ids{
      "gateEnabled",     "gateThreshold", "gateRelease", "gateHold",      "gateRange",
      "pitchEnabled",    "pitchSemitones", "pitchStep",  "pitchTonality", "pitchWindow",
      "pitchMix",        "toneEqEnabled", "toneBass",    "toneMid",       "toneTreble",
      "inputLevel",      "outputLevel",
  };
  return ids;
}

bool Pitch3000Processor::isBusesLayoutSupported(const BusesLayout& layouts) const {
  const auto out = layouts.getMainOutputChannelSet();
  const auto in = layouts.getMainInputChannelSet();
  if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
  return in == out;
}

void Pitch3000Processor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  hostSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
  const int blockSize = juce::jmax(1, samplesPerBlock);

  pitchShift.prepare(hostSampleRate, blockSize);
  updateLatency();
  inputGate.prepare(hostSampleRate);

  const juce::dsp::ProcessSpec spec{hostSampleRate, static_cast<juce::uint32>(blockSize), 2};
  bassFilter.prepare(spec);
  midFilter.prepare(spec);
  trebleFilter.prepare(spec);
  dcBlocker.prepare(spec);

  const double rate = hostSampleRate;
  // First-order 5 Hz high-pass: same DC blocker TONE3000 uses.
  *dcBlocker.state = *juce::dsp::IIR::Coefficients<float>::makeFirstOrderHighPass(rate, 5.0f);
  *bassFilter.state = *juce::dsp::IIR::Coefficients<float>::makeLowShelf(
      rate, clampBelowNyquist(rate, 150.0f), 0.707f, 1.0f);
  *midFilter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(
      rate, clampBelowNyquist(rate, 425.0f), 0.7f, 1.0f);
  *trebleFilter.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf(
      rate, clampBelowNyquist(rate, 1800.0f), 0.707f, 1.0f);
  bassFilter.reset();
  midFilter.reset();
  trebleFilter.reset();
  dcBlocker.reset();
  eqParamsDirty = true;

  inputGainSmoother.reset(hostSampleRate, 0.02);
  outputGainSmoother.reset(hostSampleRate, 0.02);
  inputGainSmoother.setCurrentAndTargetValue(mainStageGain(pInputLevel->load()));
  outputGainSmoother.setCurrentAndTargetValue(mainStageGain(pOutputLevel->load()));

  gateWasEnabled = false;
  toneEqWasEnabled = false;
  inputGate.reset();
}

void Pitch3000Processor::releaseResources() {
  bassFilter.reset();
  midFilter.reset();
  trebleFilter.reset();
  dcBlocker.reset();
  inputGate.reset();
}

void Pitch3000Processor::updateLatency() {
  int latency = 0;
  if (pPitchEnabled != nullptr && pPitchWindow != nullptr && hostSampleRate > 0.0 &&
      pPitchEnabled->load() >= 0.5f) {
    const int index = static_cast<int>(std::lround(pPitchWindow->load()));
    latency = PitchShift::latencySamples(PitchShift::windowFromIndex(index), hostSampleRate);
  }
  setLatencySamples(latency);  // no-op when unchanged
}

void Pitch3000Processor::parameterChanged(const juce::String& parameterID, float) {
  if (parameterID == "pitchEnabled" || parameterID == "pitchWindow") updateLatency();
}

void Pitch3000Processor::updateEqCoefficients() {
  const double rate = hostSampleRate;
  const float bassDb = 4.0f * (lastBass - 5.0f);
  const float midDb = 3.0f * (lastMid - 5.0f);
  const float trebleDb = 2.0f * (lastTreble - 5.0f);
  *bassFilter.state = *juce::dsp::IIR::Coefficients<float>::makeLowShelf(
      rate, clampBelowNyquist(rate, 150.0f), 0.707f, juce::Decibels::decibelsToGain(bassDb));
  *midFilter.state = *juce::dsp::IIR::Coefficients<float>::makePeakFilter(
      rate, clampBelowNyquist(rate, 425.0f), midDb < 0.0f ? 1.5f : 0.7f,
      juce::Decibels::decibelsToGain(midDb));
  *trebleFilter.state = *juce::dsp::IIR::Coefficients<float>::makeHighShelf(
      rate, clampBelowNyquist(rate, 1800.0f), 0.707f, juce::Decibels::decibelsToGain(trebleDb));
}

void Pitch3000Processor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  midiMapper.processMidi(midi);

  const int numChannels = juce::jmin(2, buffer.getNumChannels());
  const int numSamples = buffer.getNumSamples();
  if (numChannels <= 0 || numSamples <= 0) return;
  for (int ch = numChannels; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, numSamples);

  // Input gain.
  inputGainSmoother.setTargetValue(mainStageGain(pInputLevel->load()));
  inputGainSmoother.applyGain(buffer, numSamples);

  // Noise gate (post input gain, so the threshold's dB meaning matches the
  // level heading into the shifter).
  const bool gateEnabled = pGateEnabled->load() >= 0.5f;
  if (gateEnabled) {
    if (!gateWasEnabled) inputGate.reset();
    inputGate.setParams({pGateThreshold->load(), pGateRelease->load(), pGateHold->load(),
                         pGateRange->load()});
    inputGate.process(buffer);
  }
  gateWasEnabled = gateEnabled;

  // Pitch shift (after the gate, so it works on real transients).
  const bool pitchEnabled = pPitchEnabled->load() >= 0.5f;
  PitchShift::Params pp;
  const float semitones = pPitchSemitones->load();
  pp.semitones = pPitchStep->load() >= 0.5f ? std::round(semitones) : semitones;
  const float tonalityHz = pPitchTonality->load();
  pp.tonalityHz = tonalityHz < PitchShift::kTonalityOffHz ? tonalityHz : 0.0f;
  const int windowIndex = static_cast<int>(std::lround(pPitchWindow->load()));
  pp.window = PitchShift::windowFromIndex(windowIndex);
  pp.mix = pPitchMix->load();
  pitchShift.setEnabled(pitchEnabled);
  if (pitchShift.isRunning()) {
    pitchShift.setParams(pp);
    pitchShift.process(buffer);
  }

  // DC blocker and the global three-band tone stack.
  {
    juce::dsp::AudioBlock<float> block(buffer);
    juce::dsp::ProcessContextReplacing<float> context(block);
    dcBlocker.process(context);
  }
  const bool toneEqEnabled = pToneEqEnabled->load() >= 0.5f;
  if (toneEqEnabled) {
    if (!toneEqWasEnabled) {
      bassFilter.reset();
      midFilter.reset();
      trebleFilter.reset();
    }
    const float bass = pToneBass->load();
    const float mid = pToneMid->load();
    const float treble = pToneTreble->load();
    if (!juce::exactlyEqual(bass, lastBass) || !juce::exactlyEqual(mid, lastMid) ||
        !juce::exactlyEqual(treble, lastTreble)) {
      lastBass = bass;
      lastMid = mid;
      lastTreble = treble;
      eqParamsDirty = true;
    }
    if (eqParamsDirty) {
      updateEqCoefficients();
      eqParamsDirty = false;
    }
    juce::dsp::AudioBlock<float> block(buffer);
    juce::dsp::ProcessContextReplacing<float> context(block);
    bassFilter.process(context);
    midFilter.process(context);
    trebleFilter.process(context);
  }
  toneEqWasEnabled = toneEqEnabled;

  // Output gain.
  outputGainSmoother.setTargetValue(mainStageGain(pOutputLevel->load()));
  outputGainSmoother.applyGain(buffer, numSamples);
}

juce::AudioProcessorEditor* Pitch3000Processor::createEditor() { return new Pitch3000Editor(*this); }

void Pitch3000Processor::getStateInformation(juce::MemoryBlock& destData) {
  juce::ValueTree root("PITCH3000_STATE");
  root.appendChild(parameters.copyState(), nullptr);
  const auto midi = midiMapper.toValueTree();
  if (midi.isValid()) root.appendChild(midi, nullptr);
  if (auto xml = root.createXml()) copyXmlToBinary(*xml, destData);
}

void Pitch3000Processor::setStateInformation(const void* data, int sizeInBytes) {
  auto xml = getXmlFromBinary(data, sizeInBytes);
  if (!xml) return;
  auto root = juce::ValueTree::fromXml(*xml);
  if (!root.isValid() || !root.hasType("PITCH3000_STATE")) return;

  const auto paramType = parameters.state.getType();
  const auto paramState = root.getChildWithName(paramType);
  if (paramState.isValid()) parameters.replaceState(paramState);

  bool restoredMidi = false;
  for (int i = 0; i < root.getNumChildren(); ++i) {
    const auto child = root.getChild(i);
    if (child.getType() != paramType) {
      midiMapper.restoreFromValueTree(child);
      restoredMidi = true;
      break;
    }
  }
  if (!restoredMidi) midiMapper.restoreFromValueTree(juce::ValueTree());

  updateLatency();
}

// JUCE plugin entry point (VST3 / CLAP / Standalone).
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Pitch3000Processor(); }
