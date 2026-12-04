#include "text_file.hpp"

#include <memory>

namespace text_file {
namespace {

void on_loaded(GObject* src, GAsyncResult* res, gpointer data) {
  std::unique_ptr<LoadDone> done(static_cast<LoadDone*>(data));
  char* contents = nullptr;
  gsize len = 0;
  GError* err = nullptr;
  if (!g_file_load_contents_finish(G_FILE(src), res, &contents, &len, nullptr, &err)) {
    if (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_NOT_FOUND)) (*done)("", 0, true, nullptr);
    else (*done)(nullptr, 0, false, err->message);
    g_error_free(err);
    return;
  }
  // g_utf8_validate() with a length also rejects NUL bytes, i.e. binary files.
  if (g_utf8_validate(contents, (gssize)len, nullptr)) (*done)(contents, len, false, nullptr);
  else (*done)(nullptr, 0, false, "The file isn’t UTF-8 text.");
  g_free(contents);
}

void on_saved(GObject* src, GAsyncResult* res, gpointer data) {
  std::unique_ptr<SaveDone> done(static_cast<SaveDone*>(data));
  GError* err = nullptr;
  if (g_file_replace_contents_finish(G_FILE(src), res, nullptr, &err)) {
    (*done)(nullptr);
  } else {
    (*done)(err->message);
    g_error_free(err);
  }
}

}  // namespace

void load(GFile* file, LoadDone done) {
  g_file_load_contents_async(file, nullptr, on_loaded, new LoadDone(std::move(done)));
}

void save(GFile* file, GBytes* contents, SaveDone done) {
  // GIO keeps its own reference to `contents` until the write finishes.
  g_file_replace_contents_bytes_async(file, contents, nullptr, FALSE, G_FILE_CREATE_NONE, nullptr, on_saved,
                                      new SaveDone(std::move(done)));
}

}  // namespace text_file
