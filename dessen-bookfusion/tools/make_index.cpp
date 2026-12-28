// Writes a library.idx for a folder of test books with CrossPoint's own index
// builder, on the desktop. Built and run by tools/make_library.py.
// stdin: path \t title \t author \t size \t time \t series \t seriesIndex, a book per line.
#include <cstdio>
#include <iostream>
#include <sstream>

#include "Epub.h"
#include "LibraryBuilder.h"

// LibraryBuilder.cpp's AO3 piggyback-write path calls this (src/util/BookCacheUtils.cpp
// in the real build); the real LibraryBuilderTest host target stubs it inline for the same
// reason, since nothing here has an actual per-book cache directory to invalidate.
bool clearBookCachePreservingUserState(const std::string&, bool) { return true; }

int main(int argc, char** argv) {
  std::string line;
  while (std::getline(std::cin, line)) {
    std::istringstream in(line);
    std::string path, title, author, size, time, series, seriesIndex;
    std::getline(in, path, '\t'), std::getline(in, title, '\t'), std::getline(in, author, '\t');
    std::getline(in, size, '\t'), std::getline(in, time, '\t');
    std::getline(in, series, '\t'), std::getline(in, seriesIndex, '\t');
    fake::add(path, std::string(std::stoul(size), 'x'), static_cast<uint32_t>(std::stoul(time)));
    bookMetadata[path] = {title, author, series, seriesIndex, "", true};
  }
  // add() makes a book's folder but not that folder's own parents.
  for (bool more = true; more;) {
    more = false;
    for (const auto& [path, node] : std::map(fake::files)) {
      std::string parent = path.substr(0, path.find_last_of('/'));
      if (parent.empty() || fake::files.count(parent)) continue;
      fake::add(parent, "");
      fake::files[parent]->directory = true;
      more = true;
    }
  }
  library::BuildStats stats;
  if (argc != 2 || !library::buildLibraryIndex("/", stats, true)) return 1;
  const auto& bytes = fake::files[library::libraryIndexPath()]->bytes;
  FILE* out = fopen(argv[1], "wb");
  if (!out || fwrite(bytes.data(), 1, bytes.size(), out) != bytes.size()) return 1;
  fclose(out);
  fprintf(stderr, "%u books in %u folders, %zu bytes\n", stats.books, stats.folders, bytes.size());
}
