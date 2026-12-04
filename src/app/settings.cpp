#include "settings.hpp"

#include <glib.h>

#include <algorithm>

namespace {

constexpr const char* kGroup = "editor";

std::string config_path() {
  char* p = g_build_filename(g_get_user_config_dir(), "editor", "settings.ini", nullptr);
  std::string s(p);
  g_free(p);
  return s;
}

}  // namespace

const char* theme_mode_name(ThemeMode m) {
  return m == ThemeMode::Light ? "light" : m == ThemeMode::Dark ? "dark" : "system";
}

ThemeMode theme_mode_from(const std::string& name) {
  return name == "light" ? ThemeMode::Light : name == "dark" ? ThemeMode::Dark : ThemeMode::System;
}

void Settings::load() {
  GKeyFile* kf = g_key_file_new();
  if (!g_key_file_load_from_file(kf, config_path().c_str(), G_KEY_FILE_NONE, nullptr)) {
    g_key_file_free(kf);
    return;
  }
  auto get_bool = [&](const char* key, bool& out) {
    GError* err = nullptr;
    gboolean v = g_key_file_get_boolean(kf, kGroup, key, &err);
    if (err) g_error_free(err);
    else out = v;
  };
  auto get_int = [&](const char* key, int& out) {
    GError* err = nullptr;
    int v = g_key_file_get_integer(kf, kGroup, key, &err);
    if (err) g_error_free(err);
    else out = v;
  };
  auto get_str = [&](const char* key, std::string& out) {
    char* v = g_key_file_get_string(kf, kGroup, key, nullptr);
    if (v) out = v;
    g_free(v);
  };

  std::string theme_str;
  get_str("theme", theme_str);
  theme = theme_mode_from(theme_str);
  get_str("font", font);
  get_bool("line_numbers", line_numbers);
  get_bool("highlight_line", highlight_line);
  get_bool("word_wrap", word_wrap);
  get_bool("status_bar", status_bar);
  get_bool("auto_indent", auto_indent);
  get_bool("insert_spaces", insert_spaces);
  get_int("tab_width", tab_width);
  get_int("window_width", win_width);
  get_int("window_height", win_height);
  get_bool("maximized", maximized);
  get_bool("gpu_rendering", gpu_rendering);
  get_bool("desktop_ui_font", desktop_ui_font);
  g_key_file_free(kf);

  tab_width = std::clamp(tab_width, 1, 16);
  win_width = std::max(win_width, 320);
  win_height = std::max(win_height, 240);
}

void Settings::save() const {
  GKeyFile* kf = g_key_file_new();
  g_key_file_set_string(kf, kGroup, "theme", theme_mode_name(theme));
  g_key_file_set_string(kf, kGroup, "font", font.c_str());
  g_key_file_set_boolean(kf, kGroup, "line_numbers", line_numbers);
  g_key_file_set_boolean(kf, kGroup, "highlight_line", highlight_line);
  g_key_file_set_boolean(kf, kGroup, "word_wrap", word_wrap);
  g_key_file_set_boolean(kf, kGroup, "status_bar", status_bar);
  g_key_file_set_boolean(kf, kGroup, "auto_indent", auto_indent);
  g_key_file_set_boolean(kf, kGroup, "insert_spaces", insert_spaces);
  g_key_file_set_integer(kf, kGroup, "tab_width", tab_width);
  g_key_file_set_integer(kf, kGroup, "window_width", win_width);
  g_key_file_set_integer(kf, kGroup, "window_height", win_height);
  g_key_file_set_boolean(kf, kGroup, "maximized", maximized);
  g_key_file_set_boolean(kf, kGroup, "gpu_rendering", gpu_rendering);
  g_key_file_set_boolean(kf, kGroup, "desktop_ui_font", desktop_ui_font);

  std::string path = config_path();
  char* dir = g_path_get_dirname(path.c_str());
  g_mkdir_with_parents(dir, 0755);
  g_free(dir);
  g_key_file_save_to_file(kf, path.c_str(), nullptr);
  g_key_file_free(kf);
}
