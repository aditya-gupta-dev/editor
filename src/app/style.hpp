#pragma once
// The app's stylesheet: desktop palette + editor font -> CSS for the editor's widgets.

#include <pango/pango.h>

#include <string>

#include "core/palette.hpp"

// desktop_ui_font: keep the desktop's UI font for the chrome instead of the editor's family.
std::string style_css(const palette::Colors& colors, const PangoFontDescription* font, bool desktop_ui_font);

// The desktop's monospace font (GNOME interface setting), or "Monospace 11".
std::string style_desktop_monospace();
