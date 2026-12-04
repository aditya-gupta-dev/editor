#pragma once
// User preferences, stored in ~/.config/editor/settings.ini.
//
// Standalone: depends only on GLib.

#include <string>

enum class ThemeMode { System, Light, Dark };

struct Settings {
  ThemeMode theme = ThemeMode::System;
  std::string font;  // Pango font description; empty = the desktop's monospace font
  bool line_numbers = true;
  bool highlight_line = true;
  bool word_wrap = false;
  bool status_bar = true;
  bool auto_indent = true;
  bool insert_spaces = true;
  int tab_width = 4;
  int win_width = 920;
  int win_height = 640;
  bool maximized = false;
  // GPU rendering loads the OpenGL/Vulkan drivers (70+ MB). Off by default:
  // a text editor renders fine on the CPU. Takes effect on the next start.
  bool gpu_rendering = false;

  void load();
  void save() const;
};

const char* theme_mode_name(ThemeMode m);  // "system", "light", "dark"
ThemeMode theme_mode_from(const std::string& name);
