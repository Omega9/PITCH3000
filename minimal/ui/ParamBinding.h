// A view's handle on one host parameter (same gesture model as TONE3000's
// ParamBinding, but bound directly to the RangedAudioParameter, without the
// Backend/chain services layer).
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <functional>
#include <memory>

namespace p3k::ui {

class ParamBinding {
public:
  explicit ParamBinding(juce::RangedAudioParameter* param) : param_(param) {
    if (param_ == nullptr) return;
    attachment_ = std::make_unique<juce::ParameterAttachment>(
        *param_, [this](float) { changed(); });
    lastSent_ = param_->getValue();
  }

  ~ParamBinding() {
    if (dragging_) endGesture();
  }

  float normalised() const { return param_ != nullptr ? param_->getValue() : 0.0f; }
  bool boolValue() const { return normalised() >= 0.5f; }

  // One-shot writes (a click, a typed value, a reset): a complete gesture.
  void set(float normalised) {
    if (param_ == nullptr) return;
    const float clamped = juce::jlimit(0.0f, 1.0f, normalised);
    if (juce::exactlyEqual(clamped, lastSent_) &&
        juce::exactlyEqual(clamped, param_->getValue()))
      return;
    lastSent_ = clamped;
    attachment_->setValueAsCompleteGesture(param_->convertFrom0to1(clamped));
  }
  void set(bool value) { set(value ? 1.0f : 0.0f); }

  void beginGesture() {
    if (param_ == nullptr || dragging_) return;
    dragging_ = true;
    attachment_->beginGesture();
  }

  void dragTo(float normalised) {
    if (param_ == nullptr) return;
    if (!dragging_) beginGesture();
    const float clamped = juce::jlimit(0.0f, 1.0f, normalised);
    if (juce::exactlyEqual(clamped, lastSent_)) return;
    lastSent_ = clamped;
    attachment_->setValueAsPartOfGesture(param_->convertFrom0to1(clamped));
  }

  void endGesture() {
    if (param_ == nullptr || !dragging_) return;
    dragging_ = false;
    attachment_->endGesture();
    lastSent_ = param_->getValue();
  }

  bool dragging() const { return dragging_; }

  // Fired on the message thread after the parameter changed from anywhere
  // (host automation, a preset, another control); suppressed mid-drag.
  std::function<void()> onChange;

private:
  void changed() {
    if (dragging_) return;
    lastSent_ = param_->getValue();
    if (onChange) onChange();
  }

  juce::RangedAudioParameter* param_ = nullptr;
  std::unique_ptr<juce::ParameterAttachment> attachment_;
  bool dragging_ = false;
  float lastSent_ = 0.0f;
};

}  // namespace p3k::ui
