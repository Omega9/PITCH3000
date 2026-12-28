#include "PresetStore.h"

#include <algorithm>
#include <map>

namespace {

bool writeTextViaTemp(const juce::File& file, const juce::String& text) {
  file.getParentDirectory().createDirectory();
  auto temp = file.getSiblingFile(file.getFileName() + ".tmp");
  if (!temp.replaceWithText(text)) return false;
  return temp.moveFileTo(file);
}

bool isReservedDeviceName(const juce::String& name) {
  const auto base = name.toUpperCase().upToFirstOccurrenceOf(".", false, false);
  if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL") return true;
  if (base.length() == 4 && (base.startsWith("COM") || base.startsWith("LPT")))
    return base[3] >= '1' && base[3] <= '9';
  return false;
}

}  // namespace

PresetStore::PresetStore(const juce::File& baseDir) {
  dir_ = baseDir;
  if (dir_ == juce::File()) {
    // JUCE's per-user application data folder:
    //   Linux:   ~/.config (or $XDG_CONFIG_HOME)
    //   macOS:   ~/Library/Application Support
    //   Windows: %APPDATA% (Roaming)
    const auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
    dir_ = appData.getChildFile("Omega9").getChildFile("PITCH3000").getChildFile("Presets");
    // One-time migration from the old PITCH3000/Presets location.
    const auto oldDir = appData.getChildFile("PITCH3000").getChildFile("Presets");
    if (!dir_.exists() && oldDir.isDirectory()) {
      dir_.getParentDirectory().createDirectory();
      if (!oldDir.moveFileTo(dir_)) oldDir.copyDirectoryTo(dir_);
    }
  }
}

juce::ValueTree PresetStore::emptyPreset(const juce::String& id, const juce::String& name) {
  juce::ValueTree tree(kPresetTag);
  tree.setProperty("version", kFormatVersion, nullptr);
  tree.setProperty("id", id, nullptr);
  tree.setProperty("name", name, nullptr);
  tree.appendChild(juce::ValueTree(kParamsTag), nullptr);
  return tree;
}

bool PresetStore::migratePreset(juce::ValueTree& preset) {
  if (!preset.isValid() || !preset.hasType(kPresetTag)) return false;
  const int version = static_cast<int>(preset.getProperty("version", 1));
  if (version >= kFormatVersion) return false;
  auto params = preset.getChildWithName(kParamsTag);
  if (params.isValid()) {
    if (version < 2 && params.hasProperty("pitchWindow")) {
      const int oldIndex = juce::roundToInt(static_cast<double>(params.getProperty("pitchWindow")));
      // 10 ms and 20 ms both land on the first surviving window (20 ms);
      // 30/40/60 ms shift down by one.
      params.setProperty("pitchWindow", static_cast<double>(juce::jlimit(0, 3, oldIndex - 1)), nullptr);
    }
    if (version < 3) {
      const auto ensure = [&](const char* id, double v) {
        if (!params.hasProperty(id)) params.setProperty(id, v, nullptr);
      };
      ensure("pedalEnabled", 0.0);
      ensure("pedalSemitones", 0.0);
      ensure("pedalStep", 1.0);
      ensure("pedalTonality", 20000.0);
      ensure("pedalMix", 1.0);
      ensure("pedalCc", 4.0);
    }
  }
  preset.setProperty("version", kFormatVersion, nullptr);
  return true;
}

juce::ValueTree PresetStore::makeDefaultPreset() {
  auto tree = emptyPreset(kDefaultPresetId, kDefaultPresetName);
  auto params = tree.getChildWithName(kParamsTag);
  const auto set = [&](const char* id, double v) { params.setProperty(id, v, nullptr); };
  // Real (denormalised) units, matching TONE3000 parameter ranges.
  set("toneBass", 5.0);         // flat
  set("toneMid", 5.0);
  set("toneTreble", 5.0);
  set("toneEqEnabled", 1.0);
  set("gateEnabled", 1.0);
  set("gateThreshold", -80.0);
  set("gateRelease", 50.0);
  set("gateHold", 20.0);
  set("gateRange", 80.0);
  set("pitchEnabled", 1.0);     // Default turns the shifter on
  set("pitchSemitones", 0.0);
  set("pitchStep", 1.0);
  set("pitchTonality", 20000.0);  // top = Off (pure shift)
  set("pitchWindow", 1.0);        // index 1 = 30 ms
  set("pitchMix", 1.0);
  // PEDAL block: off by default, its own pitch settings, CC 4 (Foot Pedal).
  set("pedalEnabled", 0.0);
  set("pedalSemitones", 0.0);
  set("pedalStep", 1.0);
  set("pedalTonality", 20000.0);
  set("pedalMix", 1.0);
  set("pedalCc", 4.0);
  return tree;
}

juce::String PresetStore::sanitizeStem(const juce::String& name) {
  juce::String out;
  bool lastDash = false;
  for (int i = 0; i < name.length(); ++i) {
    const auto c = name[i];
    const bool bad = c < 32 || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' ||
                     c == '"' || c == '<' || c == '>' || c == '|';
    if (bad) {
      if (!lastDash) out += "-";
      lastDash = true;
    } else {
      out += juce::String::charToString(c);
      lastDash = false;
    }
  }
  out = out.trim();
  while (out.startsWithChar('.') || out.startsWithChar('~')) out = out.substring(1);
  while (out.endsWithChar('.') || out.endsWithChar(' ')) out = out.dropLastCharacters(1);
  if (isReservedDeviceName(out)) out = "_" + out;
  while (out.getNumBytesAsUTF8() > 100) out = out.dropLastCharacters(1);
  while (out.endsWithChar('.') || out.endsWithChar(' ')) out = out.dropLastCharacters(1);
  if (out.isEmpty()) out = "Preset";
  return out;
}

juce::File PresetStore::uniqueFile(const juce::File& dir, const juce::String& stem,
                                   const juce::File& self) {
  juce::File file = dir.getChildFile(stem + kExtension);
  int n = 2;
  while (file.existsAsFile() && file != self) {
    file = dir.getChildFile(stem + " " + juce::String(n) + kExtension);
    ++n;
  }
  return file;
}

juce::ValueTree PresetStore::readPresetFile(const juce::File& file) {
  if (!file.existsAsFile()) return {};
  auto xml = juce::XmlDocument::parse(file);
  if (xml == nullptr) return {};
  auto tree = juce::ValueTree::fromXml(*xml);
  if (!tree.hasType(kPresetTag)) return {};
  if (!tree.getChildWithName(kParamsTag).isValid()) return {};
  migratePreset(tree);
  return tree;
}

bool PresetStore::writePresetFile(const juce::File& file, const juce::ValueTree& preset) {
  if (!preset.isValid() || !preset.hasType(kPresetTag)) return false;
  auto xml = preset.createXml();
  if (xml == nullptr) return false;
  return writeTextViaTemp(file, xml->toString());
}

std::vector<juce::String> PresetStore::readOrder() const {
  std::vector<juce::String> ids;
  const auto file = orderFile();
  if (!file.existsAsFile()) return ids;
  const auto parsed = juce::JSON::parse(file.loadFileAsString());
  if (const auto* arr = parsed.getArray()) {
    for (const auto& v : *arr) {
      const auto id = v.toString();
      if (id.isNotEmpty()) ids.push_back(id);
    }
  }
  return ids;
}

bool PresetStore::writeOrder(const std::vector<juce::String>& ids) const {
  juce::Array<juce::var> arr;
  for (const auto& id : ids) arr.add(id);
  return writeTextViaTemp(orderFile(), juce::JSON::toString(juce::var(arr)));
}

std::vector<PresetStore::Info> PresetStore::listUser() const {
  std::vector<Info> result;
  if (!dir_.exists()) return result;

  std::map<juce::String, Info> byId;
  for (const auto& file : dir_.findChildFiles(juce::File::findFiles, false,
                                              juce::String("*") + kExtension)) {
    const auto tree = readPresetFile(file);
    if (!tree.isValid()) continue;
    Info info;
    info.id = tree.getProperty("id").toString();
    if (info.id.isEmpty()) info.id = file.getFileNameWithoutExtension();
    info.name = tree.getProperty("name").toString();
    if (info.name.isEmpty()) info.name = file.getFileNameWithoutExtension();
    info.file = file;
    byId[info.id] = info;
  }

  // Known order first, then anything new sorted by name.
  for (const auto& id : readOrder()) {
    const auto it = byId.find(id);
    if (it == byId.end()) continue;
    result.push_back(it->second);
    byId.erase(it);
  }
  std::vector<Info> remaining;
  for (auto& kv : byId) remaining.push_back(kv.second);
  std::sort(remaining.begin(), remaining.end(), [](const Info& a, const Info& b) {
    return a.name.compareIgnoreCase(b.name) < 0;
  });
  result.insert(result.end(), remaining.begin(), remaining.end());
  return result;
}

std::vector<PresetStore::Info> PresetStore::list() const {
  std::vector<Info> result;
  result.push_back(Info{kDefaultPresetId, kDefaultPresetName, juce::File(), true});
  const auto user = listUser();
  result.insert(result.end(), user.begin(), user.end());
  return result;
}

juce::File PresetStore::fileForId(const juce::String& id) const {
  if (id.isEmpty() || id == kDefaultPresetId || !dir_.exists()) return {};
  for (const auto& file : dir_.findChildFiles(juce::File::findFiles, false,
                                              juce::String("*") + kExtension)) {
    const auto tree = readPresetFile(file);
    if (!tree.isValid()) continue;
    auto treeId = tree.getProperty("id").toString();
    if (treeId.isEmpty()) treeId = file.getFileNameWithoutExtension();
    if (treeId == id) return file;
  }
  return {};
}

juce::ValueTree PresetStore::load(const juce::String& id) const {
  if (id == kDefaultPresetId) return makeDefaultPreset();
  const auto file = fileForId(id);
  if (file == juce::File()) return {};
  return readPresetFile(file);
}

PresetStore::Info PresetStore::save(const juce::String& rawName,
                                    const juce::ValueTree& preset) const {
  Info out;
  juce::String name = rawName.trim();
  if (name.isEmpty()) name = "Preset";
  dir_.createDirectory();

  const auto user = listUser();
  const Info* existing = nullptr;
  for (const auto& info : user)
    if (info.name.equalsIgnoreCase(name)) {
      existing = &info;
      break;
    }

  juce::String id;
  juce::File file;
  if (existing != nullptr) {
    id = existing->id;
    file = existing->file;
  } else {
    if (name.equalsIgnoreCase(kDefaultPresetName)) {
      int n = 2;
      while (true) {
        const auto candidate = juce::String(kDefaultPresetName) + " " + juce::String(n);
        bool taken = false;
        for (const auto& info : user)
          if (info.name.equalsIgnoreCase(candidate)) {
            taken = true;
            break;
          }
        if (!taken) {
          name = candidate;
          break;
        }
        ++n;
      }
    }
    id = juce::Uuid().toString();
    file = uniqueFile(dir_, sanitizeStem(name));
  }

  auto tree = preset.isValid() && preset.hasType(kPresetTag) ? preset.createCopy()
                                                             : emptyPreset(id, name);
  if (!tree.getChildWithName(kParamsTag).isValid())
    tree.appendChild(juce::ValueTree(kParamsTag), nullptr);
  tree.setProperty("version", kFormatVersion, nullptr);
  tree.setProperty("id", id, nullptr);
  tree.setProperty("name", name, nullptr);
  if (!writePresetFile(file, tree)) return {};

  auto order = readOrder();
  if (std::find(order.begin(), order.end(), id) == order.end()) {
    order.push_back(id);
    writeOrder(order);
  }

  out.id = id;
  out.name = name;
  out.file = file;
  return out;
}

bool PresetStore::rename(const juce::String& id, const juce::String& rawNewName) const {
  if (id == kDefaultPresetId) return false;
  const auto newName = rawNewName.trim();
  if (newName.isEmpty()) return false;
  if (newName.equalsIgnoreCase(kDefaultPresetName)) return false;

  for (const auto& info : listUser())
    if (info.id != id && info.name.equalsIgnoreCase(newName)) return false;

  const auto file = fileForId(id);
  if (file == juce::File()) return false;
  auto tree = readPresetFile(file);
  if (!tree.isValid()) return false;
  tree.setProperty("name", newName, nullptr);

  const auto newFile = uniqueFile(dir_, sanitizeStem(newName), file);
  if (!writePresetFile(newFile, tree)) return false;
  if (newFile != file) file.deleteFile();
  return true;
}

bool PresetStore::remove(const juce::String& id) const {
  if (id == kDefaultPresetId) return false;
  const auto file = fileForId(id);
  if (file == juce::File()) return false;
  const bool ok = file.deleteFile();
  auto order = readOrder();
  order.erase(std::remove(order.begin(), order.end(), id), order.end());
  writeOrder(order);
  return ok;
}

bool PresetStore::move(const juce::String& id, int delta) const {
  if (id == kDefaultPresetId) return false;
  auto user = listUser();
  int index = -1;
  for (size_t i = 0; i < user.size(); ++i)
    if (user[i].id == id) {
      index = static_cast<int>(i);
      break;
    }
  if (index < 0) return false;
  const int target = juce::jlimit(0, static_cast<int>(user.size()) - 1, index + delta);
  if (target == index) return false;
  auto moved = user[static_cast<size_t>(index)];
  user.erase(user.begin() + index);
  user.insert(user.begin() + target, moved);
  std::vector<juce::String> ids;
  for (const auto& info : user) ids.push_back(info.id);
  return writeOrder(ids);
}
