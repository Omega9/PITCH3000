#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include "MidiMapper.h"
#include "NoiseGate.h"
#include "PitchShift.h"
#include "PresetStore.h"

// Minimal PITCH3000 processor: input gain -> noise gate -> pitch shifter ->
// DC blocker -> three-band tone stack -> output gain. No NAM/IR chain, no
// network. Parameter ids match TONE3000's, so MIDI maps and host automation
// carry over.
class Pitch3000Processor : public juce::AudioProcessor,
                           private juce::AudioProcessorValueTreeState::Listener {
public:
  Pitch3000Processor();
  ~Pitch3000Processor() override;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override;
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "PITCH3000"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 0.0; }

  // Host program list == preset list (Default first, then user presets in
  // their saved order); program changes from the host or MIDI load presets.
  int getNumPrograms() override;
  int getCurrentProgram() override;
  void setCurrentProgram(int index) override;
  const juce::String getProgramName(int index) override;
  juce::String getProgramNameIndexed(int category, int index) const;
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState parameters;
  MidiMapper midiMapper;
  PresetStore presetStore;

  // Fires on the message thread whenever the MIDI map (or learn state)
  // changes, so the editor can refresh its MIDI page.
  juce::ChangeBroadcaster midiMapBroadcaster;
  // Fires when presets are saved/renamed/removed/reordered or the active
  // preset changes.
  juce::ChangeBroadcaster presetsChanged;

  // ---- Presets -----------------------------------------------------------
  struct PresetInfo {
    juce::String id, name;
    bool builtin = false;
  };
  std::vector<PresetStore::Info> listPresets() const { return presetStore.list(); }
  juce::String activePresetId() const { return activePresetId_; }
  juce::String activePresetName() const { return activePresetName_; }
  bool isPresetDirty() const { return presetDirty.load(); }
  bool loadPreset(const juce::String& id);
  bool savePresetAs(const juce::String& name);
  bool renamePreset(const juce::String& id, const juce::String& newName);
  bool removePreset(const juce::String& id);
  bool movePreset(const juce::String& id, int delta);
  void loadPresetAtIndex(int index);
  void stepPreset(int delta);
  int activePresetIndex() const;
  // Fresh "Preset N" not currently taken (for the New button).
  juce::String suggestedNewPresetName() const;
  // Name prefilled in the Save dialog for the current preset.
  juce::String suggestedSaveName() const;
  void setPresetStoreDirectoryForTesting(const juce::File& dir);

  static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

  // Parameters offered on the MIDI mapping page, in display order.
  static const juce::StringArray& mappableParameterIds();
  // Every parameter stored in presets (all sound params + pedalCc).
  static const juce::StringArray& presetParameterIds();

  // ---- PEDAL MIDI CC selection -------------------------------------------
  void armPedalCcLearn() { pedalLearnArmed.store(true); }
  void cancelPedalCcLearn() { pedalLearnArmed.store(false); }
  bool isPedalCcLearnArmed() const { return pedalLearnArmed.load(); }
  bool isPedalActive() const {
    return pedalActive.load() && pPedalEnabled != nullptr && pPedalEnabled->load() >= 0.5f;
  }

private:
  void parameterChanged(const juce::String& parameterID, float newValue) override;
  void updateLatency();
  void updateEqCoefficients();
  bool applyPresetTree(const juce::ValueTree& tree);
  juce::ValueTree capturePresetTree() const;

  // PEDAL block state (written by the audio thread from incoming CC events;
  // read by the UI on the message thread).
  std::atomic<bool> pedalHeld{false};        // last selected CC value >= 64
  std::atomic<bool> pedalActive{false};      // pedalEnabled && pedalHeld
  std::atomic<bool> pedalLearnArmed{false};
  std::atomic<float>* pPedalEnabled = nullptr;
  std::atomic<float>* pPedalSemitones = nullptr;
  std::atomic<float>* pPedalStep = nullptr;
  std::atomic<float>* pPedalTonality = nullptr;
  std::atomic<float>* pPedalMix = nullptr;
  std::atomic<float>* pPedalCc = nullptr;

  juce::String activePresetId_{PresetStore::kDefaultPresetId};
  juce::String activePresetName_{PresetStore::kDefaultPresetName};
  std::atomic<bool> applyingPreset{false};
  std::atomic<bool> presetDirty{false};

  std::atomic<float>* pToneBass = nullptr;
  std::atomic<float>* pToneMid = nullptr;
  std::atomic<float>* pToneTreble = nullptr;
  std::atomic<float>* pToneEqEnabled = nullptr;
  std::atomic<float>* pGateEnabled = nullptr;
  std::atomic<float>* pGateThreshold = nullptr;
  std::atomic<float>* pGateRelease = nullptr;
  std::atomic<float>* pGateHold = nullptr;
  std::atomic<float>* pGateRange = nullptr;
  std::atomic<float>* pPitchEnabled = nullptr;
  std::atomic<float>* pPitchSemitones = nullptr;
  std::atomic<float>* pPitchStep = nullptr;
  std::atomic<float>* pPitchTonality = nullptr;
  std::atomic<float>* pPitchWindow = nullptr;
  std::atomic<float>* pPitchMix = nullptr;

  NoiseGate inputGate;
  PitchShift pitchShift;

  // ProcessorDuplicator runs one filter per channel, so a single monomorphised
  // filter object handles mono and stereo buffers alike (same as TONE3000).
  using StereoFilter =
      juce::dsp::ProcessorDuplicator<juce::dsp::IIR::Filter<float>, juce::dsp::IIR::Coefficients<float>>;
  StereoFilter bassFilter;
  StereoFilter midFilter;
  StereoFilter trebleFilter;
  StereoFilter dcBlocker;

  double hostSampleRate = 48000.0;
  bool gateWasEnabled = false;
  bool toneEqWasEnabled = false;
  bool eqParamsDirty = true;
  float lastBass = -1.0f, lastMid = -1.0f, lastTreble = -1.0f;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Pitch3000Processor)
};
