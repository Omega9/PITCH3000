// PITCH3000's on-disk preset store: one readable XML file (.p3kpreset) per
// user preset in JUCE's per-user application data folder, plus a built-in
// Default preset (GATE and PITCH enabled, every parameter at its factory
// default). Ordering is kept in order.json next to the files.
#pragma once

#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>

#include <vector>

class PresetStore {
public:
  struct Info {
    juce::String id;
    juce::String name;
    juce::File file;  // empty for the built-in Default
    bool builtin = false;
  };

  static constexpr const char* kExtension = ".p3kpreset";
  static constexpr const char* kPresetTag = "PITCH3000_PRESET";
  static constexpr const char* kParamsTag = "PARAMS";
  static constexpr const char* kDefaultPresetId = "default";
  static constexpr const char* kDefaultPresetName = "Default";

  explicit PresetStore(const juce::File& baseDir = {});

  juce::File directory() const { return dir_; }

  // Default preset: GATE and PITCH enabled, everything else at factory
  // defaults. Values are real (denormalised) parameter units, pitchWindow is
  // the choice index (0=10 ms, 1=20, 2=30, 3=40, 4=60).
  static juce::ValueTree makeDefaultPreset();
  static juce::ValueTree emptyPreset(const juce::String& id, const juce::String& name);

  // All presets in display order: Default first, then user presets in
  // order.json order, unknown files after them sorted by name.
  std::vector<Info> list() const;
  // User presets only (no built-in Default).
  std::vector<Info> listUser() const;

  // Full preset tree by id; invalid when missing/corrupt.
  juce::ValueTree load(const juce::String& id) const;

  // Save under `name`: overwrites a user preset with the same name (same id
  // and file), otherwise creates a new file with a sanitised, unique stem.
  // A name colliding with the built-in "Default" becomes "Default 2", etc.
  Info save(const juce::String& name, const juce::ValueTree& preset) const;

  // Rename a user preset: id stays, name and file name follow newName.
  bool rename(const juce::String& id, const juce::String& newName) const;
  bool remove(const juce::String& id) const;
  // Move a user preset by `delta` steps within the user list; persists order.
  bool move(const juce::String& id, int delta) const;

  static juce::String sanitizeStem(const juce::String& name);
  static juce::ValueTree readPresetFile(const juce::File& file);
  static bool writePresetFile(const juce::File& file, const juce::ValueTree& preset);

private:
  juce::File orderFile() const { return dir_.getChildFile("order.json"); }
  std::vector<juce::String> readOrder() const;
  bool writeOrder(const std::vector<juce::String>& ids) const;
  juce::File fileForId(const juce::String& id) const;
  static juce::File uniqueFile(const juce::File& dir, const juce::String& stem,
                               const juce::File& self = {});

  juce::File dir_;
};
