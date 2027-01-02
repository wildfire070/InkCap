#include "UserCollectionsStore.h"

#include <HalStorage.h>

#include <algorithm>
#include <strings.h>

int UserCollectionsStore::indexOfNameCi(const std::string& name) const {
  for (size_t i = 0; i < collections.size(); ++i) {
    if (strcasecmp(collections[i].name.c_str(), name.c_str()) == 0) return static_cast<int>(i);
  }
  return -1;
}

void UserCollectionsStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["collections"].to<JsonArray>();
  for (const auto& c : collections) {
    JsonObject entry = arr.add<JsonObject>();
    entry["name"] = c.name;
    JsonArray paths = entry["paths"].to<JsonArray>();
    for (const auto& path : c.paths) paths.add(path);
  }
}

bool UserCollectionsStore::fromJson(JsonVariantConst doc) {
  collections.clear();
  JsonArrayConst arr = doc["collections"].as<JsonArrayConst>();
  collections.reserve(arr.size());
  for (JsonVariantConst value : arr) {
    const char* name = value["name"].as<const char*>();
    if (!name || name[0] == '\0') continue;
    Collection c;
    c.name = name;
    JsonArrayConst paths = value["paths"].as<JsonArrayConst>();
    c.paths.reserve(paths.size());
    for (JsonVariantConst path : paths) {
      const char* p = path.as<const char*>();
      if (p && p[0] != '\0') c.paths.emplace_back(p);
    }
    collections.push_back(std::move(c));
  }
  return true;
}

const std::vector<UserCollectionsStore::Collection>& UserCollectionsStore::getCollections() const {
  ensureLoaded();
  return collections;
}

std::string UserCollectionsStore::getOrCreateCollection(const std::string& name) {
  ensureLoaded();

  const int existing = indexOfNameCi(name);
  if (existing >= 0) return collections[static_cast<size_t>(existing)].name;
  collections.push_back({name, {}});
  saveToFile();
  return name;
}

bool UserCollectionsStore::addBook(const std::string& name, const std::string& path) {
  ensureLoaded();

  const int index = indexOfNameCi(name);
  if (index < 0 || path.empty()) return false;
  auto& paths = collections[static_cast<size_t>(index)].paths;
  if (std::find(paths.begin(), paths.end(), path) != paths.end()) return false;
  paths.push_back(path);
  saveToFile();
  return true;
}

bool UserCollectionsStore::removeBook(const std::string& name, const std::string& path) {
  ensureLoaded();

  const int index = indexOfNameCi(name);
  if (index < 0) return false;
  auto& paths = collections[static_cast<size_t>(index)].paths;
  const auto it = std::find(paths.begin(), paths.end(), path);
  if (it == paths.end()) return false;
  paths.erase(it);
  saveToFile();
  return true;
}

bool UserCollectionsStore::containsBook(const std::string& name, const std::string& path) const {
  ensureLoaded();

  const int index = indexOfNameCi(name);
  if (index < 0) return false;
  const auto& paths = collections[static_cast<size_t>(index)].paths;
  return std::find(paths.begin(), paths.end(), path) != paths.end();
}

bool UserCollectionsStore::removePathEverywhere(const std::string& path) {
  ensureLoaded();

  bool changed = false;
  for (auto& c : collections) {
    const auto it = std::find(c.paths.begin(), c.paths.end(), path);
    if (it != c.paths.end()) {
      c.paths.erase(it);
      changed = true;
    }
  }
  if (changed) saveToFile();
  return changed;
}

bool UserCollectionsStore::renameCollection(const std::string& name, const std::string& newName) {
  ensureLoaded();

  if (newName.empty()) return false;
  const int index = indexOfNameCi(name);
  if (index < 0) return false;
  for (size_t i = 0; i < collections.size(); ++i) {
    if (i != static_cast<size_t>(index) && strcasecmp(collections[i].name.c_str(), newName.c_str()) == 0) {
      return false;
    }
  }
  if (collections[static_cast<size_t>(index)].name == newName) return false;
  collections[static_cast<size_t>(index)].name = newName;
  saveToFile();
  return true;
}

bool UserCollectionsStore::deleteCollection(const std::string& name) {
  ensureLoaded();

  const int index = indexOfNameCi(name);
  if (index < 0) return false;
  collections.erase(collections.begin() + index);
  saveToFile();
  return true;
}

void UserCollectionsStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  ensureLoaded();

  if (oldPath == newPath) return;
  bool changed = false;
  for (auto& c : collections) {
    for (auto& p : c.paths) {
      if (p == oldPath) {
        p = newPath;
        changed = true;
      }
    }
  }
  if (changed) saveToFile();
}

bool UserCollectionsStore::pruneMissing() {
  ensureLoaded();

  bool changed = false;
  for (auto& c : collections) {
    const size_t before = c.paths.size();
    c.paths.erase(std::remove_if(c.paths.begin(), c.paths.end(),
                                 [](const std::string& path) { return !Storage.exists(path.c_str()); }),
                 c.paths.end());
    if (c.paths.size() != before) changed = true;
  }
  return changed;
}
