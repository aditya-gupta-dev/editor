#pragma once
// Calls back once when any of a set of files changes, after the writes settle.
// Files that don't exist yet are watched too (they may be created later).
//
// Standalone: depends only on GIO.

#include <gio/gio.h>

#include <functional>
#include <string>
#include <vector>

class FileWatch {
 public:
  explicit FileWatch(std::function<void()> on_change, unsigned debounce_ms = 250);
  ~FileWatch();
  FileWatch(const FileWatch&) = delete;
  FileWatch& operator=(const FileWatch&) = delete;

  void set_paths(const std::vector<std::string>& paths);  // replaces the watched set

 private:
  static void on_event(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer self);
  static gboolean on_settled(gpointer self);
  void clear();

  std::function<void()> on_change_;
  unsigned debounce_ms_;
  guint timer_ = 0;
  std::vector<std::string> paths_;
  std::vector<GFileMonitor*> monitors_;
};
