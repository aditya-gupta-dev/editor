#pragma once
// Editing operations for any GtkTextView: auto-indent, indent/unindent,
// duplicate, delete and move lines. Each operation is one undo step.
//
// Standalone: depends only on GTK.

#include <gtk/gtk.h>

namespace text_ops {

struct Options {
  int tab_width = 4;
  bool insert_spaces = true;
  bool auto_indent = true;
};

// Key bindings, for a capture-phase GtkEventControllerKey on the view:
//   Enter (auto-indent), Tab / Shift+Tab, Ctrl+D, Ctrl+Shift+K, Alt+Up/Down.
// Returns true when the key was handled.
bool handle_key(GtkTextView* view, guint keyval, GdkModifierType state, const Options& opts);

void newline(GtkTextView* view, const Options& opts);  // keeps indentation, indents after { ( [
void tab(GtkTextView* view, const Options& opts);      // indent selected lines, or insert a tab
void indent_lines(GtkTextView* view, const Options& opts, bool indent);
void duplicate(GtkTextView* view);                     // selection, or the current line
void delete_lines(GtkTextView* view);
void move_lines(GtkTextView* view, bool up);

int visual_column(const GtkTextIter* it, int tab_width);  // tabs expanded, starting at 0

}  // namespace text_ops
