#pragma once
// One editor window: header bar, text view with line numbers, find bar, status bar.
// Handles its own file open/save and unsaved-changes prompts.
//
// Window actions it provides (bind accelerators to these):
//   win.new  win.open  win.save  win.save-as  win.close  win.find  win.find-next  win.find-prev

#include <gtk/gtk.h>

#include <functional>

#include "core/text_ops.hpp"

struct EditorOptions {
  bool line_numbers = true;
  bool highlight_line = true;
  bool word_wrap = false;
  bool status_bar = true;
  text_ops::Options text;
};

struct EditorLook {
  const PangoFontDescription* font = nullptr;  // borrowed; must match the CSS font
  GdkRGBA line_number{}, line_number_current{}, line_highlight{};
  bool dark = false;
};

struct EditorParams {
  GtkApplication* app = nullptr;
  GMenuModel* menu = nullptr;             // primary menu
  const char* theme_action = nullptr;     // action for the light/dark button, or null for none
  int width = 920, height = 640;
  bool maximized = false;
  std::function<void(GtkWindow*)> on_close;  // the window is closing (remember its size, …)
};

struct EditorWindow;

EditorWindow* editor_window_new(const EditorParams& params);
EditorWindow* editor_window_from(GtkWindow* window);  // null for other windows
GtkWindow* editor_window_gtk(EditorWindow* e);
void editor_window_load(EditorWindow* e, GFile* file);  // asks about unsaved changes first
void editor_window_set_options(EditorWindow* e, const EditorOptions& options);
void editor_window_set_look(EditorWindow* e, const EditorLook& look);
