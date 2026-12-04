#pragma once
// Line-number gutter for any GtkTextView:
//   gtk_text_view_set_gutter(view, GTK_TEXT_WINDOW_LEFT, line_gutter_new(view));
// Only the visible lines are drawn; the cursor's line number gets its own color.
//
// Standalone: depends only on GTK.

#include <gtk/gtk.h>

#define LINE_TYPE_GUTTER (line_gutter_get_type())
G_DECLARE_FINAL_TYPE(LineGutter, line_gutter, LINE, GUTTER, GtkWidget)

GtkWidget* line_gutter_new(GtkTextView* view);

// `font` should match the view's font so numbers line up with the text.
void line_gutter_set_style(LineGutter* self, const PangoFontDescription* font, const GdkRGBA* number,
                           const GdkRGBA* current);
