#include "Editor.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "BoundControls.h"
#include "DimGroup.h"
#include "IconButton.h"
#include "MinimalScales.h"
#include "Pitch3000Processor.h"
#include "TextField.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace {

constexpr int kDesignW = 680;
constexpr int kDesignH = 660;
constexpr int kHeaderH = 56;
constexpr int kHintBarH = 24;

const juce::Rectangle<int> kGateCard{24, 68, 632, 164};
const juce::Rectangle<int> kPitchCard{24, 244, 632, 236};
const juce::Rectangle<int> kFooterCard{24, 492, 632, 144};
const juce::Rectangle<int> kMidiCard{24, 68, 632, 296};

using t3k::ui::ChromeIconButton;
using t3k::ui::ChromeTextButton;
using t3k::ui::DimGroup;
using t3k::ui::Fonts;
using t3k::ui::Icon;
using t3k::ui::IconButton;
using t3k::ui::Knob;
using t3k::ui::TextField;
using t3k::ui::help::Key;
namespace paint = t3k::ui::paint;
namespace theme = t3k::ui::theme;
namespace scales = t3k::ui::scales;

// ---------------------------------------------------------------------------
// MIDI targets: friendly names and groups for the MIDI mapping page.
// ---------------------------------------------------------------------------
struct MidiTargetInfo {
  const char* id;
  const char* name;
  const char* group;
};

const MidiTargetInfo kMidiTargets[] = {
    {"gateEnabled", "Gate power", "Gate"},
    {"gateThreshold", "Threshold", "Gate"},
    {"gateRelease", "Release", "Gate"},
    {"gateHold", "Hold", "Gate"},
    {"gateRange", "Range", "Gate"},
    {"pitchEnabled", "Pitch power", "Pitch shift"},
    {"pitchSemitones", "Semitones", "Pitch shift"},
    {"pitchStep", "STEP", "Pitch shift"},
    {"pitchTonality", "Tonality", "Pitch shift"},
    {"pitchWindow", "Buffer", "Pitch shift"},
    {"pitchMix", "Mix", "Pitch shift"},
    {"toneEqEnabled", "Tone power", "Tone stack"},
    {"toneBass", "Bass", "Tone stack"},
    {"toneMid", "Middle", "Tone stack"},
    {"toneTreble", "Treble", "Tone stack"},
    {"inputLevel", "Input", "Gain"},
    {"outputLevel", "Output", "Gain"},
};

const MidiTargetInfo* midiTargetInfoFor(const juce::String& id) {
  for (const auto& t : kMidiTargets)
    if (id == t.id) return &t;
  return nullptr;
}

juce::String midiTargetName(const juce::String& id) {
  const auto* t = midiTargetInfoFor(id);
  return t != nullptr ? juce::String(t->name) : id;
}

juce::String midiTargetGroup(const juce::String& id) {
  const auto* t = midiTargetInfoFor(id);
  return t != nullptr ? juce::String(t->group) : juce::String();
}

// ---------------------------------------------------------------------------
// MIDI page rows, styled after TONE3000's MidiMapSection: a bordered card of
// two-line target rows (name over group), right-aligned source + behaviour,
// icon-only re-learn / remove buttons, and a pulsing "Listening…" row with a
// typed CC field and Cancel while a learn is armed.
// ---------------------------------------------------------------------------
int lineHeightFor(float px) { return Fonts::normalLineHeight(px); }
int monoLineHeightFor(float px) { return Fonts::normalLineHeight(Fonts::mono(px)); }

class MidiRow : public juce::Component {
public:
  MidiRow(juce::String title, juce::String subtitle, bool first)
      : title_(std::move(title)), subtitle_(std::move(subtitle)), first_(first) {}

  static int targetCellHeight() { return lineHeightFor(14.0f) + 2 + lineHeightFor(11.0f); }
  virtual int contentHeight() const { return juce::jmax(targetCellHeight(), 26); }
  int rowHeight() const { return 2 * 10 + contentHeight() + (first_ ? 0 : 1); }

  void paint(juce::Graphics& g) override {
    if (!first_) {
      g.setColour(theme::kBorder);
      g.fillRect(0, 0, getWidth(), 1);
    }
    const auto cell = targetCell();
    const float top = static_cast<float>(cell.getY());
    paint::cssLine(g, title_, static_cast<float>(cell.getX()), top,
                   static_cast<float>(lineHeightFor(14.0f)), static_cast<float>(cell.getWidth()),
                   Fonts::sans(14.0f, true), theme::kWhite);
    paint::cssLine(g, subtitle_, static_cast<float>(cell.getX()),
                   top + lineHeightFor(14.0f) + 2, static_cast<float>(lineHeightFor(11.0f)),
                   static_cast<float>(cell.getWidth()), Fonts::sans(11.0f), theme::kSubtle);
  }

protected:
  juce::Rectangle<int> contentBox() const {
    return getLocalBounds().withTrimmedTop(first_ ? 0 : 1).reduced(14, 10);
  }
  virtual int trailingWidth() const = 0;
  juce::Rectangle<int> targetCell() const {
    const auto box = contentBox();
    const int h = targetCellHeight();
    return {box.getX(), box.getY() + (box.getHeight() - h) / 2, box.getWidth() - trailingWidth(), h};
  }

private:
  juce::String title_, subtitle_;
  bool first_ = true;
};

class MappingRow : public MidiRow {
public:
  MappingRow(const juce::String& title, const juce::String& subtitle,
             const juce::String& source, const juce::String& behaviour, bool first,
             std::function<void()> onRelearn, std::function<void()> onRemove)
      : MidiRow(title, subtitle, first),
        source_(source),
        behaviour_(behaviour),
        relearn_(Icon::RotateCcw, 26, 14),
        remove_(Icon::X, 26, 15) {
    for (auto* b : {&relearn_, &remove_}) {
      b->setActive(false);
      addAndMakeVisible(*b);
    }
    relearn_.setName("Re-learn");
    remove_.setName("Remove");
    relearn_.setTitle("Re-learn " + title);
    remove_.setTitle("Remove " + title);
    relearn_.setHelpText("Re-learn: press, then move a MIDI control or type its CC number.");
    remove_.setHelpText("Remove this MIDI mapping.");
    relearn_.onClick = std::move(onRelearn);
    remove_.onClick = std::move(onRemove);
  }

  int contentHeight() const override { return juce::jmax(MidiRow::contentHeight(), sourceCellHeight()); }

  void paint(juce::Graphics& g) override {
    MidiRow::paint(g);
    const auto box = contentBox();
    const int w = sourceCellWidth(), h = sourceCellHeight();
    const int x = box.getRight() - iconsWidth() - 14 - w;
    const float top = static_cast<float>(box.getY() + (box.getHeight() - h) / 2);
    paint::cssLine(g, source_, static_cast<float>(x), top, static_cast<float>(monoLineHeightFor(13.0f)),
                   static_cast<float>(w), Fonts::mono(13.0f), theme::kWhite,
                   juce::Justification::right);
    paint::cssLine(g, behaviour_, static_cast<float>(x), top + monoLineHeightFor(13.0f) + 2,
                   static_cast<float>(lineHeightFor(11.0f)), static_cast<float>(w),
                   Fonts::sans(11.0f), theme::kSubtle, juce::Justification::right);
  }

  void resized() override {
    const auto box = contentBox();
    const int y = box.getY() + (box.getHeight() - 26) / 2;
    remove_.setBounds(box.getRight() - 26, y, 26, 26);
    relearn_.setBounds(remove_.getX() - 2 - 26, y, 26, 26);
  }

private:
  static int iconsWidth() { return 2 * 26 + 2; }
  int sourceCellWidth() const {
    // +2: cssLine compares its float text width against this int width, so
    // rounding to nearest would ellipsise a value whose own glyphs set it.
    return static_cast<int>(std::ceil(juce::jmax(Fonts::width(Fonts::mono(13.0f), source_),
                                                 Fonts::width(Fonts::sans(11.0f), behaviour_)))) +
           2;
  }
  static int sourceCellHeight() { return monoLineHeightFor(13.0f) + 2 + lineHeightFor(11.0f); }
  int trailingWidth() const override { return 14 + sourceCellWidth() + 14 + iconsWidth(); }

  juce::String source_, behaviour_;
  IconButton relearn_, remove_;
};

class LearningRow : public MidiRow, private juce::Timer {
public:
  LearningRow(const juce::String& title, const juce::String& subtitle, bool first,
              const juce::String& draft, std::function<void(const juce::String&)> onDraft,
              std::function<void()> onCommit, std::function<void()> onCancel)
      : MidiRow(title, subtitle, first),
        cancel_("Cancel", Key::pitchPower) {
    cc_.setPlaceholder("CC #");
    cc_.setFont(Fonts::mono(12.0f));
    cc_.setCornerRadius(8.0f);
    cc_.setBorder(theme::kBorder);
    cc_.setPadding(4, 6, 6);
    cc_.setJustification(juce::Justification::centred);
    cc_.setAccessibleLabel("CC number");
    cc_.setText(draft, false);
    cc_.onChange = [this, cb = std::move(onDraft)](const juce::String& text) {
      const auto digits = text.retainCharacters("0123456789").substring(0, 3);
      if (digits != text) cc_.setText(digits, false);
      if (cb) cb(digits);
    };
    cc_.onEnter = std::move(onCommit);
    cc_.setHelpText("Type a CC number and press Enter to assign it.");
    cancel_.setHelpText("Cancel MIDI learn");
    cancel_.onClick = std::move(onCancel);
    addAndMakeVisible(cc_);
    addAndMakeVisible(cancel_);
    startTimerHz(30);
  }

  int contentHeight() const override { return juce::jmax(MidiRow::contentHeight(), kFieldHeight); }

  void paint(juce::Graphics& g) override {
    MidiRow::paint(g);
    const auto box = contentBox();
    const float lineH = static_cast<float>(lineHeightFor(12.0f));
    const int x = cc_.getX() - 14 - listeningWidth();
    const float top = static_cast<float>(box.getY()) + (box.getHeight() - lineH) / 2;
    const float alpha = pulseAlpha();
    g.setColour(theme::kBrandYellow.withAlpha(alpha));
    g.fillEllipse(static_cast<float>(x), top + (lineH - 7) / 2, 7.0f, 7.0f);
    paint::cssLine(g, kListening, static_cast<float>(x + 7 + 8), top, lineH, 200.0f,
                   Fonts::sans(12.0f), theme::kWhite.withAlpha(alpha));
  }

  void resized() override {
    const auto box = contentBox();
    cancel_.setBounds(box.getRight() - cancel_.getWidth(), box.getCentreY() - cancel_.getHeight() / 2,
                      cancel_.getWidth(), cancel_.getHeight());
    cc_.setBounds(cancel_.getX() - 14 - kFieldWidth, box.getCentreY() - kFieldHeight / 2,
                  kFieldWidth, kFieldHeight);
  }

private:
  static constexpr int kFieldWidth = 54;
  static constexpr int kFieldHeight = 26;
  static constexpr int kListenDot = 7;
  static constexpr int kListenGap = 8;
  static constexpr float kListenPulseMs = 1200.0f;
  static constexpr float kListenDimAlpha = 0.45f;

  inline static const juce::String kListening = juce::String::fromUTF8("Listening\xe2\x80\xa6");

  int listeningWidth() const {
    return kListenDot + kListenGap + juce::roundToInt(Fonts::width(Fonts::sans(12.0f), kListening));
  }
  int trailingWidth() const override {
    return 14 + listeningWidth() + 14 + kFieldWidth + 14 + cancel_.getWidth();
  }
  float pulseAlpha() const {
    const double t = std::fmod(static_cast<double>(juce::Time::getMillisecondCounter()),
                               kListenPulseMs) / kListenPulseMs;
    const double wave = 0.5 - 0.5 * std::cos(t * juce::MathConstants<double>::twoPi);
    return static_cast<float>(1.0 - (1.0 - kListenDimAlpha) * wave);
  }
  void timerCallback() override { repaint(); }

  TextField cc_;
  ChromeTextButton cancel_;
};

class MidiPanel : public juce::Component {
public:
  explicit MidiPanel(Pitch3000Processor& processor) : proc_(processor) {
    channelBox_.addItem("Omni", 1);
    for (int i = 1; i <= 16; ++i) channelBox_.addItem("Channel " + juce::String(i), i + 1);
    styleCombo(channelBox_);
    channelBox_.onChange = [this] {
      proc_.midiMapper.setChannelFilter(channelBox_.getSelectedId() - 1);
    };
    channelBox_.setHelpText("MIDI Channel: Omni listens on every channel; pick 1-16 to filter.");
    addAndMakeVisible(channelBox_);

    picker_.setTextWhenNothingSelected("Choose a control");
    styleCombo(picker_);
    picker_.onChange = [this] {
      const int id = picker_.getSelectedId();
      if (id > 0 && id - 1 < static_cast<int>(pickerIds_.size())) {
        const auto target = pickerIds_[static_cast<size_t>(id - 1)];
        startLearn(target);
      }
    };
    picker_.setHelpText("Control to map: pick a control, then move a MIDI knob, press a pedal or type its CC number.");
    addAndMakeVisible(picker_);

    viewport_.setViewedComponent(&rowsHost_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(8);
    addAndMakeVisible(viewport_);

    refresh();
  }

  void refresh() {
    const auto state = proc_.midiMapper.getState();
    int channel = 0;
    juce::String learnId;
    struct Mapped {
      juce::String id, source, behaviour;
    };
    std::vector<Mapped> mappings;
    if (auto* obj = state.getDynamicObject()) {
      channel = static_cast<int>(obj->getProperty("channel"));
      learnId = obj->getProperty("learnTargetId").toString();
      if (const auto* arr = obj->getProperty("mappings").getArray()) {
        for (const auto& m : *arr) {
          if (const auto* mo = m.getDynamicObject()) {
            const auto id = mo->getProperty("targetId").toString();
            const auto source = mo->getProperty("source").toString();
            const int number = static_cast<int>(mo->getProperty("number"));
            const bool isBool = id == "gateEnabled" || id == "toneEqEnabled" ||
                                id == "pitchEnabled" || id == "pitchStep";
            Mapped e;
            e.id = id;
            e.source = (source == "note" ? "Note " : "CC ") + juce::String(number);
            e.behaviour = (source == "note" || isBool) ? "Toggle" : "Continuous";
            mappings.push_back(e);
          }
        }
      }
    }
    if (learnId != armedTarget_) {
      armedTarget_ = learnId;
      ccDraft_.clear();
    }

    rows_.clear();
    rowsHost_.removeAllChildren();
    bool first = true;
    bool learnInRows = false;

    auto makeLearning = [&](const juce::String& id) {
      auto row = std::make_unique<LearningRow>(
          midiTargetName(id), midiTargetGroup(id), first, ccDraft_,
          [this](const juce::String& draft) { ccDraft_ = draft; },
          [this] { commitCc(); },
          [this] { cancelLearn(); });
      first = false;
      rows_.push_back(std::move(row));
    };

    for (const auto& m : mappings) {
      if (m.id == learnId) {
        makeLearning(m.id);
        learnInRows = true;
        continue;
      }
      const auto id = m.id;
      auto* self = this;
      auto row = std::make_unique<MappingRow>(
          midiTargetName(id), midiTargetGroup(id), m.source, m.behaviour, first,
          [self, id] { self->post([self, id] { self->startLearn(id); }); },
          [self, id] { self->post([self, id] { self->removeMapping(id); }); });
      first = false;
      rows_.push_back(std::move(row));
    }
    if (learnId.isNotEmpty() && !learnInRows) makeLearning(learnId);

    for (auto& r : rows_) rowsHost_.addAndMakeVisible(*r);
    empty_ = rows_.empty();
    rowsHost_.setVisible(!empty_);

    // Picker: the controls that do not have a mapping yet.
    pickerIds_.clear();
    picker_.clear(juce::dontSendNotification);
    const auto sep = juce::String::fromUTF8(" \xc2\xb7 ");
    for (const auto& t : kMidiTargets) {
      bool mapped = false;
      for (const auto& m : mappings)
        if (m.id == t.id) {
          mapped = true;
          break;
        }
      if (mapped) continue;
      pickerIds_.push_back(t.id);
      picker_.addItem(juce::String(t.name) + sep + t.group, static_cast<int>(pickerIds_.size()));
    }
    picker_.setSelectedId(0, juce::dontSendNotification);
    picker_.setEnabled(!pickerIds_.empty());
    picker_.setTextWhenNothingSelected(pickerIds_.empty() ? "All controls are mapped" : "Choose a control");
    picker_.setVisible(true);

    if (channelBox_.getSelectedId() != channel + 1)
      channelBox_.setSelectedId(channel + 1, juce::dontSendNotification);

    layoutRows();
    repaint();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);

    g.setColour(theme::kWhite);
    g.setFont(Fonts::sans(16.0f, true));
    g.drawText("MIDI Mapping", 24, 14, 400, 22, juce::Justification::centredLeft, false);

    g.setColour(theme::kSubtle);
    g.setFont(Fonts::sans(12.0f));
    g.drawText("Map MIDI CC or note controls to the plugin's parameters. Mappings travel with the plugin state.",
               24, 40, kDesignW - 48, 18, juce::Justification::centredLeft, false);

    paint::fill(g, kMidiCard.toFloat(), theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, kMidiCard.toFloat(), theme::kPanelCorner, theme::kBorder);

    if (empty_) {
      g.setColour(theme::kSubtle);
      g.setFont(Fonts::sans(12.0f));
      g.drawFittedText(
          "No mappings yet. Choose a control, then move it on your MIDI device or type its CC number.",
          kMidiCard.reduced(20), juce::Justification::centred, 3);
    }

    g.setColour(theme::kMuted);
    g.setFont(Fonts::sans(12.0f));
    g.drawText("Control to map", 24, 380, 300, 16, juce::Justification::centredLeft, false);
    g.drawText("MIDI Channel", 24, 446, 300, 16, juce::Justification::centredLeft, false);
    g.drawText("Omni listens on every channel.", 210, 466, 300, 26, juce::Justification::centredLeft,
               false);

    g.setColour(theme::kSubtle);
    g.drawText("Choose a control, then move your MIDI control or type its CC number. Mappings save with the plugin.",
               24, 524, kDesignW - 48, 18, juce::Justification::centredLeft, false);
  }

  void resized() override {
    viewport_.setBounds(kMidiCard.reduced(1));
    picker_.setBounds(24, 400, 320, 26);
    channelBox_.setBounds(24, 466, 170, 26);
    layoutRows();
  }

private:
  static void styleCombo(juce::ComboBox& box) {
    box.setColour(juce::ComboBox::backgroundColourId, theme::kSurfaceRaised);
    box.setColour(juce::ComboBox::textColourId, theme::kWhite);
    box.setColour(juce::ComboBox::outlineColourId, theme::kBorder);
    box.setColour(juce::ComboBox::arrowColourId, theme::kMuted);
    box.setColour(juce::PopupMenu::backgroundColourId, theme::kSurfaceRaised);
    box.setColour(juce::PopupMenu::textColourId, theme::kWhite);
    box.setColour(juce::PopupMenu::highlightedBackgroundColourId, theme::kHighlight);
    box.setColour(juce::PopupMenu::highlightedTextColourId, theme::kWhite);
  }

  void layoutRows() {
    const int width = juce::jmax(1, viewport_.getWidth());
    int y = 0;
    for (auto& r : rows_) {
      const int h = r->rowHeight();
      r->setBounds(0, y, width, h);
      y += h;
    }
    rowsHost_.setSize(width, juce::jmax(y, viewport_.getHeight()));
  }

  void post(std::function<void()> action) {
    juce::MessageManager::callAsync(
        [safe = juce::Component::SafePointer<MidiPanel>(this), run = std::move(action)] {
          if (safe != nullptr) run();
        });
  }

  void startLearn(const juce::String& id) {
    ccDraft_.clear();
    proc_.midiMapper.startLearn(id);
    refresh();
  }

  void removeMapping(const juce::String& id) {
    proc_.midiMapper.removeMapping(id);
    refresh();
  }

  void cancelLearn() {
    proc_.midiMapper.cancelLearn();
    refresh();
  }

  void commitCc() {
    if (armedTarget_.isEmpty() || ccDraft_.isEmpty()) return;
    const int number = ccDraft_.getIntValue();
    if (number <= 127) {
      proc_.midiMapper.setCcMapping(armedTarget_, number);
      ccDraft_.clear();
      refresh();
    }
  }

  Pitch3000Processor& proc_;
  juce::ComboBox picker_, channelBox_;
  juce::Viewport viewport_;
  juce::Component rowsHost_;
  std::vector<std::unique_ptr<MidiRow>> rows_;
  std::vector<juce::String> pickerIds_;
  juce::String armedTarget_, ccDraft_;
  bool empty_ = true;
};

}  // namespace

// ---------------------------------------------------------------------------
// Root: vertical GATE / PITCH / footer layout in a 680x660 design box,
// scaled by the editor; a 24px hint strip runs along the bottom.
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
        knobOptions("gateThreshold", "Threshold", 48, Knob::Thumb::primary, Knob::Variant::full,
                    &scales::gateDb(), std::nullopt, Key::gate));
    release_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateRelease"),
        knobOptions("gateRelease", "Release", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateReleaseMs(), std::nullopt, Key::gateRelease));
    hold_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateHold"),
        knobOptions("gateHold", "Hold", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateHoldMs(), std::nullopt, Key::gateHold));
    range_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("gateRange"),
        knobOptions("gateRange", "Range", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::gateRangeDb(), std::nullopt, Key::gateRange));
    // Align every knob's label slot to the same bottom line, like the
    // original Faceplate does (knobY(size) = bottom - heightFor(size)).
    const int gateBottom = 60 + Knob::heightFor(48);
    threshold_->setBounds(36, 60, 130, Knob::heightFor(48));
    release_->setBounds(236, gateBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    hold_->setBounds(354, gateBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    range_->setBounds(472, gateBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    gateDim_.addAndMakeVisible(*threshold_);
    gateDim_.addAndMakeVisible(*release_);
    gateDim_.addAndMakeVisible(*hold_);
    gateDim_.addAndMakeVisible(*range_);
    threshold_->setHelpText("Threshold: noise gate threshold, -100 to 0 dB.");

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
        knobOptions("pitchSemitones", "Semitones", 48, Knob::Thumb::primary, Knob::Variant::bipolar,
                    &scales::semitones(), pitchStepOn ? std::optional<int>(49) : std::nullopt,
                    Key::pitch));
    tonality_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchTonality"),
        knobOptions("pitchTonality", "Tonality", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tonalityHz(), std::nullopt, Key::pitchTonality));
    buffer_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchWindow"),
        knobOptions("pitchWindow", "Buffer", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &p3k::ui::scales::bufferMs(), 5, Key::pitchWindow));
    mix_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchMix"),
        knobOptions("pitchMix", "Mix", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::percent(), std::nullopt, Key::pitchMix));
    step_ = std::make_unique<p3k::ui::BoundToggle>(params->getParameter("pitchStep"), "STEP",
                                                   Key::pitchStep);

    const int pitchBottom = 52 + Knob::heightFor(48);
    semitones_->setBounds(40, 52, 150, Knob::heightFor(48));
    step_->setTopLeftPosition(220, 64 + (36 - 20) / 2);
    tonality_->setBounds(280, pitchBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    buffer_->setBounds(392, pitchBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    mix_->setBounds(504, pitchBottom - Knob::heightFor(36), 110, Knob::heightFor(36));
    pitchDim_.addAndMakeVisible(*semitones_);
    pitchDim_.addAndMakeVisible(*step_);
    pitchDim_.addAndMakeVisible(*tonality_);
    pitchDim_.addAndMakeVisible(*buffer_);
    pitchDim_.addAndMakeVisible(*mix_);
    semitones_->setHelpText("Semitones: shift the pitch, -24 to +24 semitones.");
    tonality_->setHelpText("Tonality: frequency above which the dry signal bypasses the shifter. Off: pure shift.");
    buffer_->setHelpText("Buffer: delay buffer 10/20/30/40/60 ms. Lower is less latency; reported latency is half the buffer plus 1 ms.");
    mix_->setHelpText("Mix: dry/shifted blend, 0-100% shifted.");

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
    latency_.setBounds(kPitchCard.getX() + 28, kPitchCard.getY() + 180, 300, 20);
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
    input_->setBounds(kFooterCard.getX() + 22, kFooterCard.getY() + 44, 120, Knob::heightFor(48));
    output_->setBounds(kFooterCard.getRight() - 142, kFooterCard.getY() + 44, 120,
                       Knob::heightFor(48));
    addAndMakeVisible(*input_);
    addAndMakeVisible(*output_);

    addAndMakeVisible(toneDim_);
    toneDim_.setBounds(kFooterCard);
    bass_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneBass"),
        knobOptions("toneBass", "Bass", 48, Knob::Thumb::primary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneBass));
    middle_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneMid"),
        knobOptions("toneMid", "Middle", 48, Knob::Thumb::primary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneMiddle));
    treble_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("toneTreble"),
        knobOptions("toneTreble", "Treble", 48, Knob::Thumb::primary, Knob::Variant::full,
                    &scales::tone(), std::nullopt, Key::toneTreble));
    bass_->setBounds(156, 44, 96, Knob::heightFor(48));
    middle_->setBounds(258, 44, 96, Knob::heightFor(48));
    treble_->setBounds(360, 44, 96, Knob::heightFor(48));
    toneDim_.addAndMakeVisible(*bass_);
    toneDim_.addAndMakeVisible(*middle_);
    toneDim_.addAndMakeVisible(*treble_);

    tonePower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("toneEqEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::tonePower);
    addAndMakeVisible(*tonePower_);
    tonePower_->setBounds(kFooterCard.getX() + 156, kFooterCard.getY() + 14, 20, 20);

    // Power switches dim and lock their controls while off.
    gatePower_->valueChanged = [this](bool on) { gateDim_.setOff(!on); };
    pitchPower_->valueChanged = [this](bool on) { pitchDim_.setOff(!on); };
    tonePower_->valueChanged = [this](bool on) { toneDim_.setOff(!on); };
    gateDim_.setOff(!gatePower_->binding().boolValue(), false);
    pitchDim_.setOff(!pitchPower_->binding().boolValue(), false);
    toneDim_.setOff(!tonePower_->binding().boolValue(), false);

    // ---- Header MIDI button + page ---------------------------------------
    midiButton_ = std::make_unique<ChromeTextButton>("MIDI", Key::settings);
    midiButton_->setHelpText("MIDI mapping: open the MIDI page to map CC or note controls.");
    midiButton_->setTopLeftPosition(kDesignW - 24 - midiButton_->getWidth(), 18);
    midiButton_->onClick = [this] { toggleMidi(); };
    addAndMakeVisible(*midiButton_);

    midiPanel_ = std::make_unique<MidiPanel>(proc_);
    addChildComponent(*midiPanel_);
    midiPanel_->setBounds(0, kHeaderH, kDesignW, kDesignH - kHeaderH - kHintBarH);

    startTimerHz(15);
    updateLatencyText();
  }

  ~Root() override { stopTimer(); }

  void refreshMidiIfVisible() {
    if (midiPanel_ != nullptr && midiPanel_->isVisible()) midiPanel_->refresh();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);

    // Wordmark, version (left of the MIDI button), cards.
    g.setColour(theme::kWhite);
    g.setFont(Fonts::tracked(Fonts::mono(22.0f, true), 0.08f));
    g.drawText("PITCH3000", 24, 12, 320, 32, juce::Justification::centredLeft, false);

    const int midiX = midiButton_ != nullptr ? midiButton_->getX() : kDesignW - 24;
    g.setColour(theme::kSubtle);
    g.setFont(Fonts::mono(10.0f));
    g.drawText(juce::String("v") + P3K_VERSION_STRING, midiX - 12 - 120, 18, 120, 20,
               juce::Justification::centredRight, false);

    drawCard(g, kGateCard, "GATE", {kGateCard.getX() + 20, kGateCard.getY() + 14});
    drawCard(g, kPitchCard, "PITCH", {kPitchCard.getX() + 20, kPitchCard.getY() + 14});
    drawCard(g, kFooterCard, "TONE", {kFooterCard.getX() + 184, kFooterCard.getY() + 14});

    // Hint strip along the bottom (same treatment as TONE3000's HintBar).
    const juce::Rectangle<int> hintArea(0, kDesignH - kHintBarH, kDesignW, kHintBarH);
    g.setColour(theme::kBlack);
    g.fillRect(hintArea);
    paint::hairlineH(g, 0.0f, static_cast<float>(kDesignW), static_cast<float>(hintArea.getY()),
                     theme::kBorder);
    if (hintText_.isNotEmpty()) {
      g.setColour(theme::kMuted);
      g.setFont(Fonts::sans(13.0f));
      g.drawText(hintText_, 24, hintArea.getY(), kDesignW - 48, hintArea.getHeight(),
                 juce::Justification::centredLeft, true);
    }
  }

private:
  static void drawCard(juce::Graphics& g, juce::Rectangle<int> r, const char* title,
                       juce::Point<int> titlePos) {
    paint::fill(g, r.toFloat(), theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, r.toFloat(), theme::kPanelCorner, theme::kBorder);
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
    const double ms = enabled ? PitchShift::latencyMs(PitchShift::windowFromIndex(index)) : 0.0;
    latency_.setText("Latency: " + juce::String(juce::roundToInt(ms)) + " ms",
                     juce::dontSendNotification);
  }

  // Hover hints: poll the component under the desktop pointer and show the
  // nearest ancestor's help text in the bottom strip (as HintTracker/HintBar
  // do in TONE3000). Polling also covers rows rebuilt while the pointer is
  // still over them and menus/overlays that come and go.
  void updateHoverHint() {
    const auto screen = juce::Desktop::getInstance().getMousePosition();
    const auto local = getLocalPoint(nullptr, screen);
    juce::String text;
    if (getLocalBounds().contains(local)) {
      if (auto* c = getComponentAt(local)) {
        for (auto* p = c; p != nullptr && p != this; p = p->getParentComponent()) {
          if (p->getHelpText().isNotEmpty()) {
            text = p->getHelpText();
            break;
          }
        }
      }
    }
    if (text != hintText_) {
      hintText_ = text;
      repaint(0, kDesignH - kHintBarH, kDesignW, kHintBarH);
    }
  }

  void timerCallback() override {
    updateLatencyText();
    updateHoverHint();
  }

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
  juce::String hintText_;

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
  root_->setBounds(0, 0, kDesignW, kDesignH);
  root_->setTransform(juce::AffineTransform::scale(scale));
  root_->setTopLeftPosition(juce::roundToInt((getWidth() - kDesignW * scale) * 0.5f),
                            juce::roundToInt((getHeight() - kDesignH * scale) * 0.5f));
}

void Pitch3000Editor::changeListenerCallback(juce::ChangeBroadcaster* source) {
  if (source == &processor_.midiMapBroadcaster && root_ != nullptr) root_->refreshMidiIfVisible();
}
