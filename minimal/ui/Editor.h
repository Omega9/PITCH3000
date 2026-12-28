#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>

class Pitch3000Processor;

class Pitch3000Editor : public juce::AudioProcessorEditor, private juce::ChangeListener {
public:
  explicit Pitch3000Editor(Pitch3000Processor& processor);
  ~Pitch3000Editor() override;

  void paint(juce::Graphics& g) override;
  void resized() override;

private:
  class Root;

  void changeListenerCallback(juce::ChangeBroadcaster* source) override;

  Pitch3000Processor& processor_;
  std::unique_ptr<Root> root_;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Pitch3000Editor)
};
