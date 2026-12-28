#include "Editor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "BoundControls.h"
#include "DimGroup.h"
#include "MinimalScales.h"
#include "Pitch3000Processor.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace {

constexpr int kDesignW = 680;
constexpr int kDesignH = 840;
constexpr int kHeaderH = 56;

const juce::Rectangle<int> kGateCard{24, 68, 632, 172};
const juce::Rectangle<int> kPitchCard{24, 254, 632, 380};
const juce::Rectangle<int> kFooterCard{24, 648, 632, 168};

using t3k::ui::ChromeIconButton;
using t3k::ui::ChromeTextButton;
using t3k::ui::DimGroup;
using t3k::ui::Fonts;
using t3k::ui::Icon;
using t3k::ui::Knob;
using t3k::ui::help::Key;
namespace theme = t3k::ui::theme;
namespace scales = t3k::ui::scales;

// ---------------------------------------------------------------------------
// MIDI mapping page: channel filter, per-parameter Learn / Set CC / Clear.
// ---------------------------------------------------------------------------
class MidiPanel : public juce::Component {
public:
  explicit MidiPanel(Pitch3000Processor& processor) : proc_(processor) {
    channelBox_.addItem("Omni", 1);
    for (int i = 1; i <= 16; ++i) channelBox_.addItem(juce::String(i), i + 1);
    channelBox_.setColour(juce::ComboBox::backgroundColourId, theme::kSurfaceRaised);
    channelBox_.setColour(juce::ComboBox::textColourId, theme::kWhite);
    channelBox_.setColour(juce::ComboBox::outlineColourId, theme::kBorder);
    channelBox_.setColour(juce::ComboBox::arrowColourId, theme::kMuted);
    channelBox_.onChange = [this] {
      proc_.midiMapper.setChannelFilter(channelBox_.getSelectedId() - 1);
    };
    addAndMakeVisible(channelBox_);

    const auto& ids = Pitch3000Processor::mappableParameterIds();
    rows_.reserve(static_cast<size_t>(ids.size()));
    for (const auto& id : ids) {
      auto row = std::make_unique<Row>();
      row->id = id;
      if (auto* prm = proc_.parameters.getParameter(id)) row->display = prm->getName(48);
      if (row->display.isEmpty()) row->display = id;

      row->name.setText(row->display, juce::dontSendNotification);
      row->name.setFont(Fonts::mono(12.0f));
      row->name.setColour(juce::Label::textColourId, theme::kWhite);
      row->name.setJustificationType(juce::Justification::centredLeft);
      addAndMakeVisible(row->name);

      row->map.setFont(Fonts::mono(12.0f));
      row->map.setColour(juce::Label::textColourId, theme::kMuted);
      row->map.setJustificationType(juce::Justification::centredLeft);
      row->map.setText("-", juce::dontSendNotification);
      addAndMakeVisible(row->map);

      styleButton(row->learn, "LEARN");
      addAndMakeVisible(row->learn);

      row->cc.setMultiLine(false);
      row->cc.setReturnKeyStartsNewLine(false);
      row->cc.setInputRestrictions(3, "0123456789");
      row->cc.setJustification(juce::Justification::centred);
      row->cc.setFont(Fonts::mono(12.0f));
      row->cc.setColour(juce::TextEditor::backgroundColourId, theme::kSurfaceRaised);
      row->cc.setColour(juce::TextEditor::textColourId, theme::kWhite);
      row->cc.setColour(juce::TextEditor::outlineColourId, theme::kBorder);
      row->cc.setColour(juce::TextEditor::focusedOutlineColourId, theme::kMuted);
      row->cc.setTextToShowWhenEmpty("CC", theme::kSubtle);
      addAndMakeVisible(row->cc);

      styleButton(row->setCc, "SET");
      addAndMakeVisible(row->setCc);

      styleButton(row->clear, "CLEAR");
      addAndMakeVisible(row->clear);

      Row* raw = row.get();
      raw->learn.onClick = [this, raw] {
        const auto state = proc_.midiMapper.getState();
        juce::String learnId;
        if (auto* obj = state.getDynamicObject())
          learnId = obj->getProperty("learnTargetId").toString();
        if (learnId == raw->id)
          proc_.midiMapper.cancelLearn();
        else
          proc_.midiMapper.startLearn(raw->id);
        refresh();
      };
      raw->setCc.onClick = [this, raw] {
        const auto text = raw->cc.getText().trim();
        if (text.isEmpty() || !text.containsOnly("0123456789")) return;
        const int cc = text.getIntValue();
        if (cc < 0 || cc > 127) return;
        proc_.midiMapper.setCcMapping(raw->id, cc);
        raw->cc.clear();
        refresh();
      };
      raw->clear.onClick = [this, raw] {
        proc_.midiMapper.removeMapping(raw->id);
        refresh();
      };
      raw->cc.onReturnKey = [this, raw] { raw->setCc.onClick(); };

      rows_.push_back(std::move(row));
    }
    refresh();
  }

  void refresh() {
    const auto state = proc_.midiMapper.getState();
    int channel = 0;
    juce::String learnId;
    std::map<juce::String, juce::String> mappings;
    if (auto* obj = state.getDynamicObject()) {
      channel = static_cast<int>(obj->getProperty("channel"));
      learnId = obj->getProperty("learnTargetId").toString();
      if (const auto* arr = obj->getProperty("mappings").getArray()) {
        for (const auto& m : *arr) {
          if (const auto* mo = m.getDynamicObject()) {
            const auto id = mo->getProperty("targetId").toString();
            const auto source = mo->getProperty("source").toString();
            const int number = static_cast<int>(mo->getProperty("number"));
            mappings[id] = (source == "note" ? "Note " : "CC ") + juce::String(number);
          }
        }
      }
    }
    if (channelBox_.getSelectedId() != channel + 1)
      channelBox_.setSelectedId(channel + 1, juce::dontSendNotification);

    for (auto& row : rows_) {
      const auto it = mappings.find(row->id);
      row->map.setText(it != mappings.end() ? it->second : juce::String("-"),
                       juce::dontSendNotification);
      const bool armed = learnId == row->id;
      row->learn.setButtonText(armed ? "CANCEL" : "LEARN");
      row->learn.setColour(juce::TextButton::buttonColourId,
                           armed ? theme::kBrandYellow : theme::kSurfaceRaised);
      row->learn.setColour(juce::TextButton::textColourOffId,
                           armed ? theme::kBlack : theme::kWhite);
      row->learn.repaint();
    }
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);
    g.setColour(theme::kWhite);
    g.setFont(Fonts::tracked(Fonts::mono(14.0f, true), 0.10f));
    g.drawText("MIDI MAPPING", 24, 14, 300, 20, juce::Justification::centredLeft, false);

    g.setColour(theme::kMuted);
    g.setFont(Fonts::mono(12.0f));
    g.drawText("Channel:", 24, 64, 80, 20, juce::Justification::centredLeft, false);

    // Subtle separators between rows.
    g.setColour(theme::kBorder.withAlpha(0.35f));
    for (size_t i = 1; i < rows_.size(); ++i) {
      const int y = 108 + static_cast<int>(i) * 31;
      g.fillRect(22, y, kDesignW - 44, 1);
    }

    g.setColour(theme::kSubtle);
    g.setFont(Fonts::mono(11.0f));
    g.drawText("Learn: press LEARN, then send a CC or Note. Set CC: type 0-127 and press SET. "
               "Mappings are saved with the plugin state.",
               24, kDesignH - kHeaderH - 40, kDesignW - 48, 28, juce::Justification::centredLeft,
               true);
  }

  void resized() override {
    channelBox_.setBounds(106, 62, 90, 24);
    for (size_t i = 0; i < rows_.size(); ++i) {
      auto& r = *rows_[i];
      const int y = 108 + static_cast<int>(i) * 31;
      r.name.setBounds(24, y, 224, 24);
      r.map.setBounds(252, y, 126, 24);
      r.learn.setBounds(382, y + 1, 72, 22);
      r.cc.setBounds(460, y + 1, 38, 22);
      r.setCc.setBounds(504, y + 1, 50, 22);
      r.clear.setBounds(560, y + 1, 78, 22);
    }
  }

private:
  struct Row {
    juce::String id, display;
    juce::Label name, map;
    juce::TextButton learn, setCc, clear;
    juce::TextEditor cc;
  };

  static void styleButton(juce::TextButton& b, const juce::String& text) {
    b.setButtonText(text);
    b.setColour(juce::TextButton::buttonColourId, theme::kSurfaceRaised);
    b.setColour(juce::TextButton::buttonOnColourId, theme::kBrandYellow);
    b.setColour(juce::TextButton::textColourOffId, theme::kWhite);
    b.setColour(juce::TextButton::textColourOnId, theme::kBlack);
  }

  Pitch3000Processor& proc_;
  juce::ComboBox channelBox_;
  std::vector<std::unique_ptr<Row>> rows_;
};

}  // namespace

// ---------------------------------------------------------------------------
// Root: the vertically stacked GATE / PITCH / footer layout, drawn in the
// 680x840 design box and scaled by the editor.
// ---------------------------------------------------------------------------
class Pitch3000Editor::Root : public juce::Component, private juce::Timer {
public:
  explicit Root(Pitch3000Processor& processor) : proc_(processor) {
    auto* params = &proc_.parameters;
    const bool pitchStepOn = params->getRawParameterValue("pitchStep")->load() >= 0.5f;

    auto knobOptions = [&](const char* id, const juce::String& label, int size, Knob::Thumb thumb,
                           Knob::Variant variant, const t3k::ui::KnobScale* scale,
                           std::optional<int> steps = std::nullopt,
                           std::optional<Key> helpKey = std::nullopt) {
      Knob::Options o;
      o.label = label;
      o.size = size;
      o.thumb = thumb;
      o.variant = variant;
      o.min = 0.0f;
      o.max = 1.0f;
      o.scale = scale;
      if (auto* rp = params->getParameter(id)) o.defaultValue = rp->getDefaultValue();
      o.steps = steps;
      o.help = helpKey;
      return o;
    };

    // ---- GATE card --------------------------------------------------------
    addAndMakeVisible(gateDim_);
    gateDim_.setBounds(kGateCard);
    threshold_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateThreshold"),
        knobOptions("gateThreshold", "Threshold", 56, Knob::Thumb::primary, Knob::Variant::full,
                    &scales::gateDb(), std::nullopt, Key::gate));
    release_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateRelease"),
        knobOptions("gateRelease", "Release", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateReleaseMs(), std::nullopt, Key::gateRelease));
    hold_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateHold"),
        knobOptions("gateHold", "Hold", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateHoldMs(), std::nullopt, Key::gateHold));
    range_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateRange"),
        knobOptions("gateRange", "Range", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateRangeDb(), std::nullopt, Key::gateRange));
    threshold_->setBounds(36, 52, 130, Knob::heightFor(56));
    release_->setBounds(236, 52, 110, Knob::heightFor(40));
    hold_->setBounds(354, 52, 110, Knob::heightFor(40));
    range_->setBounds(472, 52, 110, Knob::heightFor(40));
    gateDim_.addAndMakeVisible(*threshold_);
    gateDim_.addAndMakeVisible(*release_);
    gateDim_.addAndMakeVisible(*hold_);
    gateDim_.addAndMakeVisible(*range_);

    gatePower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("gateEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::gatePower);
    addAndMakeVisible(*gatePower_);
    gatePower_->setBounds(kGateCard.getRight() - 40, kGateCard.getY() + 14, 20, 20);

    // ---- PITCH card -------------------------------------------------------
    addAndMakeVisible(pitchDim_);
    pitchDim_.setBounds(kPitchCard);
    semitones_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchSemitones"),
        knobOptions("pitchSemitones", "Semitones", 72, Knob::Thumb::primary, Knob::Variant::bipolar,
                    &scales::semitones(), pitchStepOn ? std::optional<int>(49) : std::nullopt,
                    Key::pitch));
    tonality_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchTonality"),
        knobOptions("pitchTonality", "Tonality", 44, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tonalityHz(), std::nullopt, Key::pitchTonality));
    buffer_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchWindow"),
        knobOptions("pitchWindow", "Buffer", 44, Knob::Thumb::secondary, Knob::Variant::full,
                    &p3k::ui::scales::bufferMs(), 5, Key::pitchWindow));
    mix_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchMix"),
        knobOptions("pitchMix", "Mix", 44, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::percent(), std::nullopt, Key::pitchMix));
    step_ = std::make_unique<p3k::ui::BoundToggle>(params->getParameter("pitchStep"), "STEP",
                                                   Key::pitchStep);

    semitones_->setBounds(40, 54, 150, Knob::heightFor(72));
    step_->setTopLeftPosition(220, 66);
    tonality_->setBounds(220, 106, 110, Knob::heightFor(44));
    buffer_->setBounds(344, 106, 110, Knob::heightFor(44));
    mix_->setBounds(468, 106, 110, Knob::heightFor(44));
    pitchDim_.addAndMakeVisible(*semitones_);
    pitchDim_.addAndMakeVisible(*step_);
    pitchDim_.addAndMakeVisible(*tonality_);
    pitchDim_.addAndMakeVisible(*buffer_);
    pitchDim_.addAndMakeVisible(*mix_);

    pitchPower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("pitchEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::pitchPower);
    addAndMakeVisible(*pitchPower_);
    pitchPower_->setBounds(kPitchCard.getRight() - 40, kPitchCard.getY() + 14, 20, 20);

    // STEP: on = whole-semitone knob (49 detents) and the parameter snaps to
    // the nearest whole semitone; off = smooth sweep.
    step_->valueChanged = [this](bool) { syncStep(); };
    syncStep();

    latency_.setFont(Fonts::mono(12.0f));
    latency_.setColour(juce::Label::textColourId, theme::kMuted);
    latency_.setJustificationType(juce::Justification::centredLeft);
    latency_.setBounds(kPitchCard.getX() + 28, kPitchCard.getBottom() - 40, 300, 20);
    addAndMakeVisible(latency_);

    // ---- Footer: Input | Tone stack | Output ------------------------------
    input_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("inputLevel"),
        knobOptions("inputLevel", "Input", 48, Knob::Thumb::primary, Knob::Variant::bipolar,
                    &scales::gainDb(), std::nullopt, Key::inputLevel));
    output_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("outputLevel"),
        knobOptions("outputLevel", "Output", 48, Knob::Thumb::primary, Knob::Variant::bipolar,
                    &scales::gainDb(), std::nullopt, Key::outputLevel));
    input_->setBounds(kFooterCard.getX() + 22, kFooterCard.getY() + 62, 120, Knob::heightFor(48));
    output_->setBounds(kFooterCard.getRight() - 142, kFooterCard.getY() + 62, 120,
                       Knob::heightFor(48));
    addAndMakeVisible(*input_);
    addAndMakeVisible(*output_);

    addAndMakeVisible(toneDim_);
    toneDim_.setBounds(kFooterCard);
    bass_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneBass"),
        knobOptions("toneBass", "Bass", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneBass));
    middle_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneMid"),
        knobOptions("toneMid", "Middle", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneMiddle));
    treble_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneTreble"),
        knobOptions("toneTreble", "Treble", 40, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneTreble));
    bass_->setBounds(156, 62, 96, Knob::heightFor(40));
    middle_->setBounds(258, 62, 96, Knob::heightFor(40));
    treble_->setBounds(360, 62, 96, Knob::heightFor(40));
    toneDim_.addAndMakeVisible(*bass_);
    toneDim_.addAndMakeVisible(*middle_);
    toneDim_.addAndMakeVisible(*treble_);

    tonePower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("toneEqEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::tonePower);
    addAndMakeVisible(*tonePower_);
    tonePower_->setBounds(kFooterCard.getX() + 156, kFooterCard.getY() + 16, 20, 20);

    // Power switches dim and lock their controls while off.
    gatePower_->valueChanged = [this](bool on) { gateDim_.setOff(!on); };
    pitchPower_->valueChanged = [this](bool on) { pitchDim_.setOff(!on); };
    tonePower_->valueChanged = [this](bool on) { toneDim_.setOff(!on); };
    gateDim_.setOff(!gatePower_->binding().boolValue(), false);
    pitchDim_.setOff(!pitchPower_->binding().boolValue(), false);
    toneDim_.setOff(!tonePower_->binding().boolValue(), false);

    // ---- Header MIDI button + page ---------------------------------------
    midiButton_ = std::make_unique<ChromeTextButton>("MIDI", Key::settings);
    midiButton_->setHelpText("MIDI mapping");
    midiButton_->setTopLeftPosition(kDesignW - 24 - midiButton_->getWidth(), 18);
    midiButton_->onClick = [this] { toggleMidi(); };
    addAndMakeVisible(*midiButton_);

    midiPanel_ = std::make_unique<MidiPanel>(proc_);
    addChildComponent(*midiPanel_);
    midiPanel_->setBounds(0, kHeaderH, kDesignW, kDesignH - kHeaderH);

    startTimerHz(5);
    updateLatencyText();
  }

  ~Root() override { stopTimer(); }

  void refreshMidiIfVisible() {
    if (midiPanel_ != nullptr && midiPanel_->isVisible()) midiPanel_->refresh();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);

    // Wordmark and version.
    g.setColour(theme::kWhite);
    g.setFont(Fonts::tracked(Fonts::mono(22.0f, true), 0.08f));
    g.drawText("PITCH3000", 24, 12, 320, 32, juce::Justification::centredLeft, false);

    g.setColour(theme::kSubtle);
    g.setFont(Fonts::mono(10.0f));
    g.drawText(juce::String("v") + P3K_VERSION_STRING, kDesignW - 24 - 210, 18, 200, 20,
               juce::Justification::centredRight, false);

    // Cards and section titles.
    drawCard(g, kGateCard, "GATE", {kGateCard.getX() + 20, kGateCard.getY() + 14});
    drawCard(g, kPitchCard, "PITCH", {kPitchCard.getX() + 20, kPitchCard.getY() + 14});
    drawCard(g, kFooterCard, "TONE", {kFooterCard.getX() + 184, kFooterCard.getY() + 16});
  }

private:
  static void drawCard(juce::Graphics& g, juce::Rectangle<int> r, const char* title,
                       juce::Point<int> titlePos) {
    g.setColour(theme::kPanelBg);
    g.fillRoundedRectangle(r.toFloat(), theme::kPanelCorner);
    g.setColour(theme::kBorder);
    g.drawRoundedRectangle(r.toFloat().reduced(0.5f), theme::kPanelCorner, 1.0f);
    g.setColour(theme::kMuted);
    g.setFont(Fonts::tracked(Fonts::mono(12.0f, true), 0.12f));
    g.drawText(title, titlePos.x, titlePos.y, 180, 20, juce::Justification::centredLeft, false);
  }

  void syncStep() {
    const bool on = step_->binding().boolValue();
    semitones_->setSteps(on ? std::optional<int>(49) : std::nullopt);
    if (on) {
      if (auto* p = proc_.parameters.getParameter("pitchSemitones")) {
        const float real = p->convertFrom0to1(p->getValue());
        const float rounded = std::round(real);
        if (!juce::exactlyEqual(real, rounded))
          semitones_->binding().set((rounded + 24.0f) / 48.0f);
      }
    }
  }

  void toggleMidi() {
    const bool show = !midiPanel_->isVisible();
    midiPanel_->setVisible(show);
    if (show) {
      midiPanel_->refresh();
      midiPanel_->toFront(false);
    }
    midiButton_->setOpen(show);
  }

  void updateLatencyText() {
    const bool enabled = proc_.parameters.getRawParameterValue("pitchEnabled")->load() >= 0.5f;
    const int index = static_cast<int>(
        std::lround(proc_.parameters.getRawParameterValue("pitchWindow")->load()));
    const double ms =
        enabled ? PitchShift::latencyMs(PitchShift::windowFromIndex(index)) : 0.0;
    latency_.setText("Latency: " + juce::String(juce::roundToInt(ms)) + " ms",
                     juce::dontSendNotification);
  }

  void timerCallback() override { updateLatencyText(); }

  Pitch3000Processor& proc_;

  std::unique_ptr<p3k::ui::BoundKnob> threshold_, release_, hold_, range_;
  std::unique_ptr<p3k::ui::BoundKnob> semitones_, tonality_, buffer_, mix_;
  std::unique_ptr<p3k::ui::BoundKnob> input_, bass_, middle_, treble_, output_;
  std::unique_ptr<p3k::ui::BoundPowerButton> gatePower_, pitchPower_, tonePower_;
  std::unique_ptr<p3k::ui::BoundToggle> step_;
  std::unique_ptr<ChromeTextButton> midiButton_;
  DimGroup gateDim_, pitchDim_, toneDim_;
  juce::Label latency_;
  std::unique_ptr<MidiPanel> midiPanel_;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Root)
};

// ---------------------------------------------------------------------------
// Pitch3000Editor
// ---------------------------------------------------------------------------
Pitch3000Editor::Pitch3000Editor(Pitch3000Processor& processor)
    : AudioProcessorEditor(&processor), processor_(processor) {
  root_ = std::make_unique<Root>(processor_);
  addAndMakeVisible(*root_);
  processor_.midiMapBroadcaster.addChangeListener(this);

  setResizable(true, true);
  setResizeLimits(kDesignW * 3 / 5, kDesignH * 3 / 5, kDesignW * 2, kDesignH * 2);
  setSize(kDesignW, kDesignH);
}

Pitch3000Editor::~Pitch3000Editor() {
  processor_.midiMapBroadcaster.removeChangeListener(this);
}

void Pitch3000Editor::paint(juce::Graphics& g) { g.fillAll(theme::kSurface); }

void Pitch3000Editor::resized() {
  if (root_ == nullptr) return;
  const float scale =
      juce::jmin(static_cast<float>(getWidth()) / kDesignW, static_cast<float>(getHeight()) / kDesignH);
  // The root scales itself by its transform; centre it in any letterboxed box.
  root_->setBounds(0, 0, kDesignW, kDesignH);
  root_->setTransform(juce::AffineTransform::scale(scale));
  root_->setTopLeftPosition(juce::roundToInt((getWidth() - kDesignW * scale) * 0.5f),
                            juce::roundToInt((getHeight() - kDesignH * scale) * 0.5f));
}

void Pitch3000Editor::changeListenerCallback(juce::ChangeBroadcaster* source) {
  if (source == &processor_.midiMapBroadcaster && root_ != nullptr) root_->refreshMidiIfVisible();
}
