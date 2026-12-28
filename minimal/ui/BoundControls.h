// Parameter-bound wrappers around TONE3000's native controls (Knob,
// ChromeIconButton, ChromeTextButton). They keep the exact look and
// interaction of the original widgets while binding directly to APVTS
// parameters through ParamBinding.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <utility>

#include "ChromeIconButton.h"
#include "ChromeTextButton.h"
#include "Knob.h"
#include "ParamBinding.h"
#include "core/Help.h"
#include "core/Icons.h"

namespace p3k::ui {

class BoundKnob : public t3k::ui::Knob {
public:
  BoundKnob(juce::RangedAudioParameter* param, Options options)
      : Knob(std::move(options)), binding_(param) {
    Knob::setValue(binding_.normalised());
    binding_.onChange = [this] { Knob::setValue(binding_.normalised()); };
    this->onDragStateChange = [this](bool dragging) {
      if (dragging)
        binding_.beginGesture();
      else
        binding_.endGesture();
    };
    this->onChange = [this](float v) {
      if (binding_.dragging())
        binding_.dragTo(v);
      else
        binding_.set(v);
      if (valueChanged) valueChanged(v);
    };
  }

  ParamBinding& binding() { return binding_; }

  std::function<void(float)> valueChanged;

private:
  ParamBinding binding_;
};

class BoundPowerButton : public t3k::ui::ChromeIconButton {
public:
  BoundPowerButton(juce::RangedAudioParameter* param, t3k::ui::Icon icon, Tone tone,
                   t3k::ui::help::Key helpKey)
      : ChromeIconButton(icon, tone, helpKey), binding_(param) {
    setOn(binding_.boolValue());
    binding_.onChange = [this] { sync(); };
    onClick = [this] {
      binding_.set(!binding_.boolValue());
      sync();  // the host write is synchronous; don't wait for the echo
    };
  }

  ParamBinding& binding() { return binding_; }

  std::function<void(bool)> valueChanged;

private:
  void sync() {
    const bool on = binding_.boolValue();
    setOn(on);
    if (valueChanged) valueChanged(on);
  }

  ParamBinding binding_;
};

class BoundToggle : public t3k::ui::ChromeTextButton {
public:
  BoundToggle(juce::RangedAudioParameter* param, juce::String label,
              t3k::ui::help::Key helpKey)
      : ChromeTextButton(std::move(label), helpKey), binding_(param) {
    setToggleable(true);
    setToggleState(binding_.boolValue(), juce::dontSendNotification);
    setArmed(binding_.boolValue());
    binding_.onChange = [this] { sync(); };
    onClick = [this] {
      binding_.set(!binding_.boolValue());
      sync();
    };
  }

  ParamBinding& binding() { return binding_; }

  std::function<void(bool)> valueChanged;

private:
  void sync() {
    const bool on = binding_.boolValue();
    setArmed(on);
    setToggleState(on, juce::dontSendNotification);
    if (valueChanged) valueChanged(on);
  }

  ParamBinding binding_;
};

}  // namespace p3k::ui
