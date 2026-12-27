#include "FavouriteBooksStore.h"

#include <HalStorage.h>

#include <algorithm>

void FavouriteBooksStore::toJson(JsonDocument& doc) const {
  JsonArray arr = doc["paths"].to<JsonArray>();
  for (const auto& path : paths) {
    arr.add(path);
  }
}

bool FavouriteBooksStore::fromJson(JsonVariantConst doc) {
  paths.clear();
  JsonArrayConst arr = doc["paths"].as<JsonArrayConst>();
  paths.reserve(arr.size());
  for (JsonVariantConst value : arr) {
    const char* path = value.as<const char*>();
    if (path && path[0] != '\0') paths.emplace_back(path);
  }
  return true;
}

bool FavouriteBooksStore::isFavourite(const std::string& path) const {
  ensureLoaded();
  return std::find(paths.begin(), paths.end(), path) != paths.end();
}

bool FavouriteBooksStore::setFavourite(const std::string& path, const bool favourite) {
  ensureLoaded();

  const auto it = std::find(paths.begin(), paths.end(), path);
  if (favourite) {
    if (it != paths.end()) return false;
    paths.push_back(path);
  } else {
    if (it == paths.end()) return false;
    paths.erase(it);
  }
  saveToFile();
  return true;
}

bool FavouriteBooksStore::updatePath(const std::string& oldPath, const std::string& newPath) {
  ensureLoaded();

  if (oldPath == newPath) return false;
  const auto it = std::find(paths.begin(), paths.end(), oldPath);
  if (it == paths.end()) return false;
  *it = newPath;
  saveToFile();
  return true;
}

bool FavouriteBooksStore::pruneMissing() {
  ensureLoaded();

  const size_t before = paths.size();
  paths.erase(std::remove_if(paths.begin(), paths.end(), [](const std::string& path) { return !Storage.exists(path.c_str()); }),
             paths.end());
  return paths.size() != before;
}
