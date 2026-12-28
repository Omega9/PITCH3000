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
#include "Pitch3000Processor.h"
#include "TextField.h"
#include "core/Fonts.h"
#include "core/Help.h"
#include "core/Icons.h"
#include "core/Paint.h"
#include "core/Theme.h"

namespace {

constexpr int kDesignW = 520;
constexpr int kDesignH = 772;
constexpr int kHeaderH = 44;
constexpr int kHintBarH = 24;
constexpr int kCardW = kDesignW - 48;  // 24 px margins on both sides

const juce::Rectangle<int> kGateCard{24, 54, kCardW, 164};
const juce::Rectangle<int> kPitchCard{24, 226, kCardW, 170};
const juce::Rectangle<int> kPedalCard{24, 404, kCardW, 176};
const juce::Rectangle<int> kFooterCard{24, 588, kCardW, 144};
const juce::Rectangle<int> kMidiCard{24, 56, kCardW, 296};
const juce::Rectangle<int> kPresetCard{24, 56, kCardW, 430};

// Human-readable names for widely used MIDI CC numbers (the PEDAL picker
// shows "CC <n> · <name>" for these and just "CC <n>" otherwise).
const char* standardCcName(int cc) {
  switch (cc) {
    case 1: return "Modulation";
    case 2: return "Breath";
    case 4: return "Foot Pedal";
    case 5: return "Portamento Time";
    case 7: return "Volume";
    case 10: return "Pan";
    case 11: return "Expression";
    case 64: return "Sustain";
    case 65: return "Portamento";
    case 66: return "Sostenuto";
    case 67: return "Soft Pedal";
    case 68: return "Legato";
    case 71: return "Resonance";
    case 74: return "Brightness";
    case 91: return "Reverb";
    case 93: return "Chorus";
    case 120: return "All Sound Off";
    case 121: return "Reset All Controllers";
    case 123: return "All Notes Off";
    default: return nullptr;
  }
}

juce::String pedalCcLabel(int cc) {
  const char* name = standardCcName(cc);
  return name != nullptr ? "CC " + juce::String(cc) + " \xc2\xb7 " + name
                         : "CC " + juce::String(cc);
}

void styleCcCombo(juce::ComboBox& box) {
  namespace th = t3k::ui::theme;
  box.setColour(juce::ComboBox::backgroundColourId, th::kSurfaceRaised);
  box.setColour(juce::ComboBox::textColourId, th::kWhite);
  box.setColour(juce::ComboBox::outlineColourId, th::kBorder);
  box.setColour(juce::ComboBox::arrowColourId, th::kMuted);
  box.setColour(juce::PopupMenu::backgroundColourId, th::kSurfaceRaised);
  box.setColour(juce::PopupMenu::textColourId, th::kWhite);
  box.setColour(juce::PopupMenu::highlightedBackgroundColourId, th::kHighlight);
  box.setColour(juce::PopupMenu::highlightedTextColourId, th::kWhite);
}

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
    {"presetPrevious", "Previous preset", "Presets"},
    {"presetNext", "Next preset", "Presets"},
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
    picker_.setHelpText("Pick a control, then move a MIDI knob or type its CC number.");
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
                                id == "pitchEnabled" || id == "pitchStep" ||
                                id == "presetPrevious" || id == "presetNext";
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
    g.drawText("Map MIDI CC or notes to parameters. Mappings save with the plugin state.",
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
    g.drawText("Omni listens on every channel.", 188, 466, 300, 26, juce::Justification::centredLeft,
               false);

    g.setColour(theme::kSubtle);
    g.drawText("Choose a control, then move a MIDI knob or type its CC number.",
               24, 524, kDesignW - 48, 18, juce::Justification::centredLeft, false);
  }

  void resized() override {
    viewport_.setBounds(kMidiCard.reduced(1));
    picker_.setBounds(24, 400, 300, 26);
    channelBox_.setBounds(24, 466, 150, 26);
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

// ---------------------------------------------------------------------------
// Preset UI: header preset bar controls, save/rename dialog, presets page.
// ---------------------------------------------------------------------------
class PillButton : public juce::Button {
public:
  explicit PillButton(const juce::String& text) : juce::Button(text) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
  }
  void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, theme::kIconBoxRadius,
                (highlighted || down) ? theme::kHighlight : theme::kSurfaceRaised);
    paint::border(g, box, theme::kIconBoxRadius,
                  (highlighted || down) ? theme::kMuted : theme::kBorder);
    paint::capText(g, getButtonText(), box, Fonts::mono(12.0f), 12.0f, theme::kWhite);
  }
};

class PresetNameButton : public juce::Button {
public:
  PresetNameButton() : juce::Button("Preset") {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setHelpText("Preset: click to open the preset browser.");
  }
  void setLabelText(const juce::String& text) {
    if (label_ == text) return;
    label_ = text;
    repaint();
  }
  void setOpen(bool open) {
    if (open_ == open) return;
    open_ = open;
    repaint();
  }
  void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
    const auto box = getLocalBounds().toFloat();
    paint::fill(g, box, 6.0f, open_ ? theme::kHighlight : theme::kSurfaceRaised);
    paint::border(g, box, 6.0f, (open_ || highlighted || down) ? theme::kMuted : theme::kBorder);
    const auto textBox = getLocalBounds().reduced(8, 0).withTrimmedRight(18);
    paint::cssLine(g, label_, static_cast<float>(textBox.getX()),
                   static_cast<float>((getHeight() - lineHeightFor(12.0f)) / 2),
                   static_cast<float>(lineHeightFor(12.0f)), static_cast<float>(textBox.getWidth()),
                   Fonts::mono(12.0f), theme::kWhite, juce::Justification::centred);
    t3k::ui::Icons::draw(
        g, Icon::ChevronDown,
        juce::Rectangle<float>(14.0f, 14.0f)
            .withCentre({static_cast<float>(getWidth() - 13),
                         static_cast<float>(getHeight()) / 2.0f}),
        theme::kMuted);
  }

private:
  juce::String label_{"Default"};
  bool open_ = false;
};

class PresetNameDialog : public juce::Component {
public:
  PresetNameDialog() {
    field_.setPlaceholder("Preset name");
    field_.setFont(Fonts::sans(13.0f));
    field_.setAccessibleLabel("Preset name");
    field_.setHelpText("Type a preset name; press Enter to confirm.");
    field_.onEnter = [this] { commit(); };
    addAndMakeVisible(field_);

    ok_.setHelpText("Confirm");
    ok_.onClick = [this] { commit(); };
    addAndMakeVisible(ok_);
    cancel_.setHelpText("Cancel");
    cancel_.onClick = [this] { setVisible(false); };
    addAndMakeVisible(cancel_);
    setVisible(false);
  }

  void open(const juce::String& title, const juce::String& actionLabel, const juce::String& prefill,
            std::function<void(const juce::String&)> onCommit) {
    title_ = title;
    ok_.setButtonText(actionLabel);
    onCommit_ = std::move(onCommit);
    field_.setText(prefill, false);
    setVisible(true);
    toFront(true);
    field_.focus();
    repaint();
  }

  void paint(juce::Graphics& g) override {
    paint::fill(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, getLocalBounds().toFloat(), theme::kPanelCorner, theme::kBorder);
    g.setColour(theme::kWhite);
    g.setFont(Fonts::sans(14.0f, true));
    g.drawText(title_, 14, 10, getWidth() - 28, 20, juce::Justification::centredLeft, false);
  }

  void resized() override {
    field_.setBounds(14, 34, getWidth() - 28, 28);
    const int y = getHeight() - 12 - 24;
    cancel_.setBounds(getWidth() - 14 - 58, y, 58, 24);
    ok_.setBounds(cancel_.getX() - 8 - 64, y, 64, 24);
  }

private:
  void commit() {
    const auto name = field_.text().trim();
    if (name.isEmpty() || !onCommit_) return;
    auto cb = onCommit_;
    cb(name);  // callback hides the dialog on success
  }

  juce::String title_;
  TextField field_;
  PillButton ok_{"Save"};
  PillButton cancel_{"Cancel"};
  std::function<void(const juce::String&)> onCommit_;
};

class PresetRow : public juce::Component {
public:
  PresetRow(const PresetStore::Info& info, bool active, bool first, bool canUp, bool canDown,
            std::function<void()> onLoad, std::function<void()> onRename,
            std::function<void()> onRemove, std::function<void(int)> onMove)
      : title_(info.name),
        builtin_(info.builtin),
        active_(active),
        first_(first),
        up_(Icon::ChevronUp, 24, 14),
        down_(Icon::ChevronDown, 24, 14),
        rename_(Icon::Pencil, 24, 14),
        remove_(Icon::Trash2, 24, 15) {
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    setHelpText("Click to load this preset.");
    load_ = std::move(onLoad);
    if (!builtin_) {
      for (auto* b : {&up_, &down_, &rename_, &remove_}) {
        b->setActive(false);
        addAndMakeVisible(*b);
      }
      up_.setTitle("Move up");
      down_.setTitle("Move down");
      rename_.setTitle("Rename preset");
      remove_.setTitle("Delete preset");
      up_.setHelpText("Move preset up.");
      down_.setHelpText("Move preset down.");
      rename_.setHelpText("Rename preset.");
      remove_.setHelpText("Delete preset.");
      up_.setEnabled(canUp);
      down_.setEnabled(canDown);
      up_.onClick = [cb = std::move(onMove)] { cb(-1); };
      down_.onClick = [cb = std::move(onMove)] { cb(1); };
      rename_.onClick = std::move(onRename);
      remove_.onClick = std::move(onRemove);
    }
  }

  int rowHeight() const { return 2 * 9 + 34 + (first_ ? 0 : 1); }

  void paint(juce::Graphics& g) override {
    if (!first_) {
      g.setColour(theme::kBorder);
      g.fillRect(0, 0, getWidth(), 1);
    }
    const auto box = contentBox();
    int x = box.getX();
    if (active_) {
      t3k::ui::Icons::draw(
          g, Icon::Check,
          juce::Rectangle<float>(14.0f, 14.0f)
              .withCentre({static_cast<float>(x + 8), static_cast<float>(box.getCentreY())}),
          theme::kBrandYellow);
      x += 22;
    }
    const int buttonsW = builtin_ ? 0 : (4 * 24 + 3 * 2 + 10);
    const int textW = juce::jmax(10, box.getRight() - buttonsW - x);
    const float top = static_cast<float>(box.getY() + (box.getHeight() - 34) / 2);
    paint::cssLine(g, title_, static_cast<float>(x), top, static_cast<float>(lineHeightFor(14.0f)),
                   static_cast<float>(textW), Fonts::sans(14.0f, true), theme::kWhite);
    paint::cssLine(g, builtin_ ? "Built-in default" : "User preset", static_cast<float>(x),
                   top + lineHeightFor(14.0f) + 2, static_cast<float>(lineHeightFor(11.0f)),
                   static_cast<float>(textW), Fonts::sans(11.0f), theme::kSubtle);
  }

  void resized() override {
    if (builtin_) return;
    const auto box = contentBox();
    const int y = box.getCentreY() - 12;
    remove_.setBounds(box.getRight() - 24, y, 24, 24);
    rename_.setBounds(remove_.getX() - 2 - 24, y, 24, 24);
    down_.setBounds(rename_.getX() - 2 - 24, y, 24, 24);
    up_.setBounds(down_.getX() - 2 - 24, y, 24, 24);
  }

  void mouseDown(const juce::MouseEvent&) override {
    if (load_) load_();
  }

private:
  juce::Rectangle<int> contentBox() const {
    return getLocalBounds().withTrimmedTop(first_ ? 0 : 1).reduced(14, 9);
  }

  juce::String title_;
  bool builtin_;
  bool active_;
  bool first_;
  IconButton up_, down_, rename_, remove_;
  std::function<void()> load_;
};

class PresetPanel : public juce::Component {
public:
  PresetPanel(Pitch3000Processor& processor,
              std::function<void(const juce::String&, const juce::String&)> onRename)
      : proc_(processor), onRename_(std::move(onRename)) {
    search_.setPlaceholder("Search presets");
    search_.setFont(Fonts::sans(12.5f));
    search_.setLeadingIcon(Icon::Search, 13.0f, 10, theme::kMuted);
    search_.setAccessibleLabel("Search presets");
    search_.setHelpText("Search presets by name.");
    search_.onChange = [this](const juce::String&) { refresh(); };
    addAndMakeVisible(search_);

    viewport_.setViewedComponent(&rowsHost_, false);
    viewport_.setScrollBarsShown(true, false);
    viewport_.setScrollBarThickness(8);
    addAndMakeVisible(viewport_);
    refresh();
  }

  void refresh() {
    const auto all = proc_.listPresets();
    const auto activeId = proc_.activePresetId();
    const auto query = search_.text().trim();
    int userCount = 0;
    for (const auto& info : all)
      if (!info.builtin) ++userCount;
    int userIndex = 0;

    rows_.clear();
    rowsHost_.removeAllChildren();
    bool first = true;
    for (const auto& info : all) {
      int myUserIndex = -1;
      if (!info.builtin) {
        myUserIndex = userIndex;
        ++userIndex;
      }
      if (query.isNotEmpty() && !info.name.containsIgnoreCase(query)) continue;
      const auto id = info.id;
      const auto name = info.name;
      auto row = std::make_unique<PresetRow>(
          info, id == activeId, first, !info.builtin && myUserIndex > 0,
          !info.builtin && myUserIndex < userCount - 1,
          [this, id] {
            if (proc_.loadPreset(id)) setVisible(false);
          },
          [this, id, name] {
            if (onRename_) onRename_(id, name);
          },
          [this, id] {
            proc_.removePreset(id);
            refresh();
          },
          [this, id](int delta) {
            proc_.movePreset(id, delta);
            refresh();
          });
      first = false;
      rows_.push_back(std::move(row));
    }
    for (auto& r : rows_) rowsHost_.addAndMakeVisible(*r);
    empty_ = rows_.empty();
    rowsHost_.setVisible(!empty_);
    layoutRows();
    repaint();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);

    g.setColour(theme::kWhite);
    g.setFont(Fonts::sans(16.0f, true));
    g.drawText("Presets", 24, 14, 300, 22, juce::Justification::centredLeft, false);

    g.setColour(theme::kSubtle);
    g.setFont(Fonts::sans(12.0f));
    g.drawText("Click a preset to load it. Icons rename, reorder and remove user presets.",
               24, 40, kDesignW - 48, 18, juce::Justification::centredLeft, false);

    paint::fill(g, kPresetCard.toFloat(), theme::kPanelCorner, theme::kPanelBg);
    paint::border(g, kPresetCard.toFloat(), theme::kPanelCorner, theme::kBorder);

    if (empty_) {
      g.setColour(theme::kSubtle);
      g.setFont(Fonts::sans(12.0f));
      g.drawFittedText(search_.text().trim().isEmpty()
                           ? "No user presets yet. Press + in the header to save the current settings."
                           : "No matches.",
                       kPresetCard.reduced(20), juce::Justification::centred, 3);
    }

    g.setColour(theme::kSubtle);
    g.setFont(Fonts::mono(10.0f));
    paint::cssLine(g, "Presets folder: " + proc_.presetStore.directory().getFullPathName(), 24.0f,
                   514.0f, 14.0f, static_cast<float>(kDesignW - 48),
                   Fonts::mono(10.0f), theme::kSubtle);
  }

  void resized() override {
    search_.setBounds(kDesignW - 24 - 200, 12, 200, 26);
    viewport_.setBounds(kPresetCard.reduced(1));
    layoutRows();
  }

private:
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

  Pitch3000Processor& proc_;
  TextField search_;
  juce::Viewport viewport_;
  juce::Component rowsHost_;
  std::vector<std::unique_ptr<PresetRow>> rows_;
  std::function<void(const juce::String&, const juce::String&)> onRename_;
  bool empty_ = true;
};

}  // namespace

// ---------------------------------------------------------------------------
// Root: vertical GATE / PITCH / PEDAL / TONE layout in a 520x772 design box,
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
    threshold_->setBounds(22, 60, 112, Knob::heightFor(48));
    release_->setBounds(152, gateBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    hold_->setBounds(264, gateBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    range_->setBounds(376, gateBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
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
                    &scales::bufferMs(), 4, Key::pitchWindow));
    mix_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pitchMix"),
        knobOptions("pitchMix", "Mix", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::percent(), std::nullopt, Key::pitchMix));
    step_ = std::make_unique<p3k::ui::BoundToggle>(params->getParameter("pitchStep"), "STEP",
                                                   Key::pitchStep);

    const int pitchBottom = 46 + Knob::heightFor(48);
    semitones_->setBounds(28, 46, 130, Knob::heightFor(48));
    step_->setTopLeftPosition(156, 56 + (36 - 20) / 2);
    tonality_->setBounds(208, pitchBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    buffer_->setBounds(294, pitchBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    mix_->setBounds(380, pitchBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    pitchDim_.addAndMakeVisible(*semitones_);
    pitchDim_.addAndMakeVisible(*step_);
    pitchDim_.addAndMakeVisible(*tonality_);
    pitchDim_.addAndMakeVisible(*buffer_);
    pitchDim_.addAndMakeVisible(*mix_);
    semitones_->setHelpText("Semitones: shift the pitch, -24 to +24 semitones.");
    tonality_->setHelpText("Tonality: dry-bypass frequency above which the shift stops (Off = pure shift).");
    buffer_->setHelpText("Buffer: 20/30/40/60 ms. Reported latency is half the buffer plus 1 ms.");
    mix_->setHelpText("Mix: dry/shifted blend, 0-100% shifted.");
    step_->setHelpText("STEP: whole-semitone transpose. Off: smooth sweep like a whammy.");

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
    latency_.setBounds(kPitchCard.getX() + 28, kPitchCard.getY() + 130, 300, 18);
    addAndMakeVisible(latency_);

    // ---- PEDAL card -------------------------------------------------------
    addAndMakeVisible(pedalDim_);
    pedalDim_.setBounds(kPedalCard);
    pedalSemitones_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pedalSemitones"),
        knobOptions("pedalSemitones", "Semitones", 48, Knob::Thumb::primary,
                    Knob::Variant::bipolar, &scales::semitones(),
                    pitchStepOn ? std::optional<int>(49) : std::nullopt, Key::pitch));
    pedalTonality_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pedalTonality"),
        knobOptions("pedalTonality", "Tonality", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::tonalityHz(), std::nullopt, Key::pitchTonality));
    pedalMix_ = std::make_unique<p3k::ui::BoundKnob>(
        params->getParameter("pedalMix"),
        knobOptions("pedalMix", "Mix", 36, Knob::Thumb::secondary, Knob::Variant::full,
                    &scales::percent(), std::nullopt, Key::pitchMix));
    pedalStep_ = std::make_unique<p3k::ui::BoundToggle>(params->getParameter("pedalStep"), "STEP",
                                                        Key::pitchStep);
    const int pedalBottom = 46 + Knob::heightFor(48);
    pedalSemitones_->setBounds(28, 46, 130, Knob::heightFor(48));
    pedalStep_->setTopLeftPosition(156, 56 + (36 - 20) / 2);
    pedalTonality_->setBounds(208, pedalBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    pedalMix_->setBounds(294, pedalBottom - Knob::heightFor(36), 76, Knob::heightFor(36));
    pedalDim_.addAndMakeVisible(*pedalSemitones_);
    pedalDim_.addAndMakeVisible(*pedalStep_);
    pedalDim_.addAndMakeVisible(*pedalTonality_);
    pedalDim_.addAndMakeVisible(*pedalMix_);
    pedalSemitones_->setHelpText(
        "Semitones: pitch shift used while the pedal is held, -24 to +24 semitones.");
    pedalTonality_->setHelpText(
        "Tonality: dry-bypass frequency above which the pedal shift stops (Off = pure shift).");
    pedalMix_->setHelpText("Mix: dry/shifted blend used while the pedal is held.");
    pedalStep_->setHelpText(
        "STEP: whole-semitone transpose for the pedal. Off: smooth sweep like a whammy.");

    pedalPower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("pedalEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::pitchPower);
    pedalPower_->setHelpText(
        "PEDAL Power: enable the pedal override. Held while the selected CC is 64 or higher.");
    addAndMakeVisible(*pedalPower_);
    pedalPower_->setBounds(kPedalCard.getRight() - 40, kPedalCard.getY() + 14, 20, 20);

    for (int cc = 0; cc <= 127; ++cc) pedalCcBox_.addItem(pedalCcLabel(cc), cc + 1);
    styleCcCombo(pedalCcBox_);
    pedalCcBox_.setHelpText(
        "Pedal CC: MIDI CC that switches between PITCH and PEDAL settings (>= 64 = PEDAL).");
    pedalCcBox_.onChange = [this] {
      const int id = pedalCcBox_.getSelectedId();
      if (id <= 0) return;
      if (auto* p = proc_.parameters.getParameter("pedalCc")) {
        const float real = static_cast<float>(id - 1);
        if (!juce::exactlyEqual(p->convertFrom0to1(p->getValue()), real))
          p->setValueNotifyingHost(p->convertTo0to1(real));
      }
    };
    addAndMakeVisible(pedalCcBox_);
    pedalCcBox_.setBounds(kPedalCard.getX() + 28, kPedalCard.getY() + 138, 172, 26);

    pedalLearn_ = std::make_unique<ChromeTextButton>("LEARN", Key::settings);
    pedalLearn_->setHelpText(
        "Learn: press, then move the pedal; the first CC message becomes the pedal CC.");
    pedalLearn_->onClick = [this] {
      if (proc_.isPedalCcLearnArmed())
        proc_.cancelPedalCcLearn();
      else
        proc_.armPedalCcLearn();
      updatePedalUi();
    };
    addAndMakeVisible(*pedalLearn_);
    pedalLearn_->setBounds(kPedalCard.getX() + 210, kPedalCard.getY() + 138, 58, 26);

    pedalStep_->valueChanged = [this](bool) { syncPedalStep(); };
    syncPedalStep();

    // ---- Footer: Tone stack (centered) ------------------------------------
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
    // Centered three-knob tone stack inside the narrower card.
    bass_->setBounds(70, 44, 96, Knob::heightFor(48));
    middle_->setBounds(188, 44, 96, Knob::heightFor(48));
    treble_->setBounds(306, 44, 96, Knob::heightFor(48));
    toneDim_.addAndMakeVisible(*bass_);
    toneDim_.addAndMakeVisible(*middle_);
    toneDim_.addAndMakeVisible(*treble_);

    tonePower_ = std::make_unique<p3k::ui::BoundPowerButton>(
        params->getParameter("toneEqEnabled"), Icon::Power, ChromeIconButton::Tone::power,
        Key::tonePower);
    addAndMakeVisible(*tonePower_);
    tonePower_->setBounds(kFooterCard.getRight() - 40, kFooterCard.getY() + 14, 20, 20);

    // Power switches dim and lock their controls while off.
    gatePower_->valueChanged = [this](bool on) { gateDim_.setOff(!on); };
    pitchPower_->valueChanged = [this](bool on) { pitchDim_.setOff(!on); };
    pedalPower_->valueChanged = [this](bool on) { pedalDim_.setOff(!on); };
    tonePower_->valueChanged = [this](bool on) { toneDim_.setOff(!on); };
    gateDim_.setOff(!gatePower_->binding().boolValue(), false);
    pitchDim_.setOff(!pitchPower_->binding().boolValue(), false);
    pedalDim_.setOff(!pedalPower_->binding().boolValue(), false);
    toneDim_.setOff(!tonePower_->binding().boolValue(), false);

    // ---- Header MIDI button + page ---------------------------------------
    midiButton_ = std::make_unique<ChromeTextButton>("MIDI", Key::settings);
    midiButton_->setHelpText("MIDI mapping: open the MIDI page to map CC or note controls.");
    midiButton_->setTopLeftPosition(kDesignW - 20 - midiButton_->getWidth(), 10);
    midiButton_->onClick = [this] { toggleMidi(); };
    addAndMakeVisible(*midiButton_);

    midiPanel_ = std::make_unique<MidiPanel>(proc_);
    addChildComponent(*midiPanel_);
    midiPanel_->setBounds(0, kHeaderH, kDesignW, kDesignH - kHeaderH - kHintBarH);

    // ---- Header preset bar + presets page --------------------------------
    prevPreset_ = std::make_unique<IconButton>(Icon::ChevronLeft, 22, 15);
    prevPreset_->setTitle("Previous preset");
    prevPreset_->setHelpText("Previous preset.");
    prevPreset_->onClick = [this] {
      proc_.stepPreset(-1);
      refreshPresetLabel();
    };
    addAndMakeVisible(*prevPreset_);
    prevPreset_->setBounds(146, 11, 22, 22);

    nameButton_ = std::make_unique<PresetNameButton>();
    nameButton_->setBounds(170, 10, 128, 24);
    nameButton_->onClick = [this] { togglePresets(); };
    addAndMakeVisible(*nameButton_);

    nextPreset_ = std::make_unique<IconButton>(Icon::ChevronRight, 22, 15);
    nextPreset_->setTitle("Next preset");
    nextPreset_->setHelpText("Next preset.");
    nextPreset_->onClick = [this] {
      proc_.stepPreset(1);
      refreshPresetLabel();
    };
    addAndMakeVisible(*nextPreset_);
    nextPreset_->setBounds(300, 11, 22, 22);

    savePreset_ = std::make_unique<IconButton>(Icon::Save, 22, 14);
    savePreset_->setTitle("Save preset");
    savePreset_->setHelpText("Save preset under a name.");
    savePreset_->onClick = [this] { openSaveDialog(); };
    addAndMakeVisible(*savePreset_);
    savePreset_->setBounds(328, 11, 22, 22);

    newPreset_ = std::make_unique<IconButton>(Icon::Plus, 22, 15);
    newPreset_->setTitle("New preset");
    newPreset_->setHelpText("New preset: save a copy under a new name.");
    newPreset_->onClick = [this] { openNewDialog(); };
    addAndMakeVisible(*newPreset_);
    newPreset_->setBounds(354, 11, 22, 22);

    presetPanel_ = std::make_unique<PresetPanel>(
        proc_, [this](const juce::String& id, const juce::String& currentName) {
          openRenameDialog(id, currentName);
        });
    addChildComponent(*presetPanel_);
    presetPanel_->setBounds(0, kHeaderH, kDesignW, kDesignH - kHeaderH - kHintBarH);

    nameDialog_ = std::make_unique<PresetNameDialog>();
    addChildComponent(*nameDialog_);
    nameDialog_->setBounds(110, 150, 300, 104);

    startTimerHz(15);
    updateLatencyText();
    refreshPresetLabel();
    updatePedalUi();
  }

  ~Root() override { stopTimer(); }

  void refreshMidiIfVisible() {
    if (midiPanel_ != nullptr && midiPanel_->isVisible()) midiPanel_->refresh();
  }

  void presetsChanged() {
    refreshPresetLabel();
    if (presetPanel_ != nullptr && presetPanel_->isVisible()) presetPanel_->refresh();
  }

  void paint(juce::Graphics& g) override {
    g.fillAll(theme::kSurface);

    // Wordmark, version (left of the MIDI button), cards.
    g.setColour(theme::kWhite);
    g.setFont(Fonts::tracked(Fonts::mono(20.0f, true), 0.06f));
    g.drawText("PITCH3000", 20, 8, 200, 28, juce::Justification::centredLeft, false);

    const int midiX = midiButton_ != nullptr ? midiButton_->getX() : kDesignW - 20;
    g.setColour(theme::kSubtle);
    g.setFont(Fonts::mono(10.0f));
    g.drawText(juce::String("v") + P3K_VERSION_STRING, midiX - 10 - 60, 12, 60, 20,
               juce::Justification::centredRight, false);

    drawCard(g, kGateCard, "GATE", {kGateCard.getX() + 20, kGateCard.getY() + 14});
    drawCard(g, kPitchCard, "PITCH", {kPitchCard.getX() + 20, kPitchCard.getY() + 14});
    drawCard(g, kPedalCard, "PEDAL", {kPedalCard.getX() + 20, kPedalCard.getY() + 14});
    if (proc_.isPedalActive()) {
      paint::border(g, kPedalCard.toFloat(), theme::kPanelCorner, theme::kBrandYellow, 2.0f);
      g.setColour(theme::kBrandYellow);
      g.fillEllipse(static_cast<float>(kPedalCard.getX() + 76),
                    static_cast<float>(kPedalCard.getY() + 21), 7.0f, 7.0f);
    }
    drawCard(g, kFooterCard, "TONE", {kFooterCard.getX() + 20, kFooterCard.getY() + 14});

    // Hint strip along the bottom (same treatment as TONE3000's HintBar).
    const juce::Rectangle<int> hintArea(0, kDesignH - kHintBarH, kDesignW, kHintBarH);
    g.setColour(theme::kBlack);
    g.fillRect(hintArea);
    paint::hairlineH(g, 0.0f, static_cast<float>(kDesignW), static_cast<float>(hintArea.getY()),
                     theme::kBorder);
    if (hintText_.isNotEmpty()) {
      paint::cssLine(g, hintText_, 24.0f, static_cast<float>(hintArea.getY()) + 4.0f, 16.0f,
                     static_cast<float>(kDesignW - 48), Fonts::sans(12.5f), theme::kMuted);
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

  void syncPedalStep() {
    if (pedalSemitones_ == nullptr || pedalStep_ == nullptr) return;
    const bool on = pedalStep_->binding().boolValue();
    pedalSemitones_->setSteps(on ? std::optional<int>(49) : std::nullopt);
    if (on) {
      if (auto* p = proc_.parameters.getParameter("pedalSemitones")) {
        const float real = p->convertFrom0to1(p->getValue());
        const float rounded = std::round(real);
        if (!juce::exactlyEqual(real, rounded))
          pedalSemitones_->binding().set((rounded + 24.0f) / 48.0f);
      }
    }
  }

  void updatePedalUi() {
    if (auto* p = proc_.parameters.getRawParameterValue("pedalCc")) {
      const int cc = juce::jlimit(0, 127, juce::roundToInt(p->load()));
      if (pedalCcBox_.getSelectedId() != cc + 1)
        pedalCcBox_.setSelectedId(cc + 1, juce::dontSendNotification);
    }
    const bool learning = proc_.isPedalCcLearnArmed();
    if (pedalLearn_ != nullptr) pedalLearn_->setArmed(learning);
    const bool active = proc_.isPedalActive();
    if (active != lastPedalActive_ || learning != lastPedalLearn_) {
      lastPedalActive_ = active;
      lastPedalLearn_ = learning;
      repaint(kPedalCard.expanded(2));
    }
  }

  void toggleMidi() {
    const bool show = !midiPanel_->isVisible();
    if (show) {
      presetPanel_->setVisible(false);
      nameDialog_->setVisible(false);
      refreshPresetLabel();
    }
    midiPanel_->setVisible(show);
    if (show) {
      midiPanel_->refresh();
      midiPanel_->toFront(false);
    }
    midiButton_->setOpen(show);
  }

  void togglePresets() {
    const bool show = !presetPanel_->isVisible();
    if (show) {
      if (midiPanel_->isVisible()) {
        midiPanel_->setVisible(false);
        midiButton_->setOpen(false);
      }
      nameDialog_->setVisible(false);
    }
    presetPanel_->setVisible(show);
    if (show) {
      presetPanel_->refresh();
      presetPanel_->toFront(false);
    }
    refreshPresetLabel();
  }

  void openSaveDialog() {
    nameDialog_->open("Save Preset", "Save", proc_.suggestedSaveName(),
                      [this](const juce::String& name) {
                        if (proc_.savePresetAs(name)) {
                          nameDialog_->setVisible(false);
                          presetsChanged();
                        }
                      });
    nameDialog_->setBounds(110, 150, 300, 104);
    nameDialog_->toFront(true);
  }

  void openNewDialog() {
    nameDialog_->open("New Preset", "Create", proc_.suggestedNewPresetName(),
                      [this](const juce::String& name) {
                        if (proc_.savePresetAs(name)) {
                          nameDialog_->setVisible(false);
                          presetsChanged();
                        }
                      });
    nameDialog_->setBounds(110, 150, 300, 104);
    nameDialog_->toFront(true);
  }

  void openRenameDialog(const juce::String& id, const juce::String& currentName) {
    nameDialog_->open("Rename Preset", "Rename", currentName,
                      [this, id](const juce::String& name) {
                        if (proc_.renamePreset(id, name)) {
                          nameDialog_->setVisible(false);
                          presetsChanged();
                        }
                      });
    nameDialog_->setBounds(110, 150, 300, 104);
    nameDialog_->toFront(true);
  }

  void refreshPresetLabel() {
    if (nameButton_ == nullptr) return;
    auto label = proc_.activePresetName();
    if (proc_.isPresetDirty()) label += " *";
    nameButton_->setLabelText(label);
    nameButton_->setOpen(presetPanel_ != nullptr && presetPanel_->isVisible());
  }

  void updateLatencyText() {
    const bool pitchEnabled =
        proc_.parameters.getRawParameterValue("pitchEnabled")->load() >= 0.5f;
    const bool pedalEnabled =
        proc_.parameters.getRawParameterValue("pedalEnabled")->load() >= 0.5f;
    const bool enabled = pitchEnabled || pedalEnabled;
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
    updatePedalUi();
    updateHoverHint();
    refreshPresetLabel();
  }

  Pitch3000Processor& proc_;

  std::unique_ptr<p3k::ui::BoundKnob> threshold_, release_, hold_, range_;
  std::unique_ptr<p3k::ui::BoundKnob> semitones_, tonality_, buffer_, mix_;
  std::unique_ptr<p3k::ui::BoundKnob> pedalSemitones_, pedalTonality_, pedalMix_;
  std::unique_ptr<p3k::ui::BoundKnob> bass_, middle_, treble_;
  std::unique_ptr<p3k::ui::BoundPowerButton> gatePower_, pitchPower_, pedalPower_, tonePower_;
  std::unique_ptr<p3k::ui::BoundToggle> step_, pedalStep_;
  std::unique_ptr<ChromeTextButton> midiButton_, pedalLearn_;
  DimGroup gateDim_, pitchDim_, pedalDim_, toneDim_;
  juce::ComboBox pedalCcBox_;
  bool lastPedalActive_ = false, lastPedalLearn_ = false;
  juce::Label latency_;
  std::unique_ptr<MidiPanel> midiPanel_;
  std::unique_ptr<IconButton> prevPreset_, nextPreset_, savePreset_, newPreset_;
  std::unique_ptr<PresetNameButton> nameButton_;
  std::unique_ptr<PresetPanel> presetPanel_;
  std::unique_ptr<PresetNameDialog> nameDialog_;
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
  processor_.presetsChanged.addChangeListener(this);

  setResizable(true, true);
  setResizeLimits(kDesignW * 3 / 5, kDesignH * 3 / 5, kDesignW * 2, kDesignH * 2);
  setSize(kDesignW, kDesignH);
}

Pitch3000Editor::~Pitch3000Editor() {
  processor_.midiMapBroadcaster.removeChangeListener(this);
  processor_.presetsChanged.removeChangeListener(this);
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
  if (root_ == nullptr) return;
  if (source == &processor_.midiMapBroadcaster)
    root_->refreshMidiIfVisible();
  else if (source == &processor_.presetsChanged)
    root_->presetsChanged();
}
