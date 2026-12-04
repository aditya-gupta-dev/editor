#pragma once
// Asynchronous load and save of UTF-8 text files.
//
// Standalone: depends only on GIO.

#include <gio/gio.h>

#include <functional>

namespace text_file {

// `error` is null on success. A file that doesn't exist loads as empty text
// with `missing` set. Files that aren't valid UTF-8 (or contain NUL bytes) fail.
using LoadDone = std::function<void(const char* text, gsize len, bool missing, const char* error)>;
void load(GFile* file, LoadDone done);

// Replaces the file atomically. `error` is null on success.
using SaveDone = std::function<void(const char* error)>;
void save(GFile* file, GBytes* contents, SaveDone done);

}  // namespace text_file
