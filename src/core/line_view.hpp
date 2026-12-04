#pragma once
// A GtkTextView that can paint a highlight behind the cursor's line.
// Redraws only when the cursor moves to another line.
//
// Standalone: depends only on GTK.

#include <gtk/gtk.h>

#define LINE_TYPE_VIEW (line_view_get_type())
G_DECLARE_FINAL_TYPE(LineView, line_view, LINE, VIEW, GtkTextView)

GtkWidget* line_view_new();
void line_view_set_highlight(LineView* self, bool enabled, const GdkRGBA* color);
