#pragma once
// Desktop color palette.
//
// Reads the light and dark colors that the desktop's theme generator wrote
// (matugen, wallust, pywal, Gradience, or a hand-made gtk.css). Sources, in order:
//   ~/.config/gtk-4.0/gtk.css, ~/.config/gtk-3.0/gtk.css   @define-color, incl. @import-ed files
//   ~/.cache/wal/colors.json                                pywal
//   a built-in neutral palette
//
// Standalone: depends only on GDK and GLib.

#include <gdk/gdk.h>

#include <string>
#include <vector>

namespace palette {

struct Colors {
  GdkRGBA bg, fg;                // main surface and text
  GdkRGBA chrome_bg, chrome_fg;  // bars around the content
  GdkRGBA accent, accent_fg;
  GdkRGBA popover_bg, popover_fg;
  GdkRGBA border;
  GdkRGBA dim;      // secondary text (e.g. line numbers)
  GdkRGBA line_hl;  // subtle accent-tinted surface (e.g. current line)
  bool dark;
};

struct Set {
  Colors light{}, dark{};
  std::string source;               // file the colors came from, or "built-in"
  std::vector<std::string> files;   // files the result depends on; watch them to stay in sync
  int single_scheme = -1;           // the source had one scheme only: 0 light, 1 dark
};

Set load();
void dump(const Set& set);  // prints the palette to stderr

GdkRGBA mix(const GdkRGBA& a, const GdkRGBA& b, double t);
GdkRGBA with_alpha(GdkRGBA c, double alpha);
std::string to_css(const GdkRGBA& c);

}  // namespace palette
