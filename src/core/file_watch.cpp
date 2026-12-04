#include "file_watch.hpp"

FileWatch::FileWatch(std::function<void()> on_change, unsigned debounce_ms)
    : on_change_(std::move(on_change)), debounce_ms_(debounce_ms) {}

FileWatch::~FileWatch() {
  clear();
  if (timer_) g_source_remove(timer_);
}

void FileWatch::clear() {
  for (GFileMonitor* m : monitors_) {
    g_signal_handlers_disconnect_by_data(m, this);
    g_file_monitor_cancel(m);
    g_object_unref(m);
  }
  monitors_.clear();
}

void FileWatch::set_paths(const std::vector<std::string>& paths) {
  if (paths == paths_) return;
  clear();
  paths_ = paths;
  for (const std::string& path : paths_) {
    GFile* f = g_file_new_for_path(path.c_str());
    GFileMonitor* m = g_file_monitor_file(f, G_FILE_MONITOR_NONE, nullptr, nullptr);
    g_object_unref(f);
    if (!m) continue;
    g_signal_connect(m, "changed", G_CALLBACK(on_event), this);
    monitors_.push_back(m);
  }
}

void FileWatch::on_event(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent event, gpointer data) {
  if (event == G_FILE_MONITOR_EVENT_ATTRIBUTE_CHANGED) return;
  auto* self = static_cast<FileWatch*>(data);
  if (self->timer_) g_source_remove(self->timer_);
  self->timer_ = g_timeout_add(self->debounce_ms_, on_settled, self);
}

gboolean FileWatch::on_settled(gpointer data) {
  auto* self = static_cast<FileWatch*>(data);
  self->timer_ = 0;
  if (self->on_change_) self->on_change_();
  return G_SOURCE_REMOVE;
}
