#include "style.hpp"

#include <gio/gio.h>

#include <algorithm>
#include <utility>
#include <vector>

namespace {

using palette::mix;
using palette::to_css;
using palette::with_alpha;

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t");
  if (a == std::string::npos) return {};
  return s.substr(a, s.find_last_not_of(" \t") - a + 1);
}

// "font-family: ..." for f's families, monospace as the fallback.
std::string family_css(const PangoFontDescription* f) {
  std::string families;
  const char* family = pango_font_description_get_family(f);
  gchar** parts = g_strsplit(family ? family : "monospace", ",", -1);
  for (int i = 0; parts[i]; i++) {
    std::string name = trim(parts[i]);
    if (name.empty()) continue;
    std::string esc;
    for (char c : name) {
      if (c == '"' || c == '\\') esc += '\\';
      esc += c;
    }
    families += "\"" + esc + "\", ";
  }
  g_strfreev(parts);
  families += "monospace";
  return "font-family: " + families + ";";
}

std::string font_css(const PangoFontDescription* f) {
  char size[G_ASCII_DTOSTR_BUF_SIZE];  // locale-independent decimal point
  g_ascii_formatd(size, sizeof size, "%.2f", pango_font_description_get_size(f) / (double)PANGO_SCALE);
  bool absolute = pango_font_description_get_size_is_absolute(f);
  int weight = std::clamp((int)pango_font_description_get_weight(f), 100, 1000);
  PangoStyle style = pango_font_description_get_style(f);
  const char* style_str = style == PANGO_STYLE_ITALIC ? "italic" : style == PANGO_STYLE_OBLIQUE ? "oblique" : "normal";
  return family_css(f) + " font-size: " + size + (absolute ? "px" : "pt") +
         "; font-weight: " + std::to_string(weight) + "; font-style: " + style_str + ";";
}

std::string fill(std::string t, const std::vector<std::pair<const char*, std::string>>& vars) {
  for (const auto& [name, value] : vars) {
    std::string key = std::string("{{") + name + "}}";
    for (size_t p = 0; (p = t.find(key, p)) != std::string::npos; p += value.size()) t.replace(p, key.size(), value);
  }
  return t;
}

const char* kTemplate = R"CSS(
window.ed-window, window.ed-window.background { background-color: {{bg}}; color: {{fg}}; }

window.ed-window headerbar {
  background: {{chrome}}; color: {{chrome_fg}};
  box-shadow: none; border: none; border-bottom: 1px solid {{border}};
  min-height: 38px; padding: 0 6px;
}
window.ed-window headerbar button {
  background: none; color: {{chrome_fg}}; border: none; box-shadow: none; outline: none;
  border-radius: 8px; min-width: 28px; min-height: 28px; padding: 2px 6px;
}
window.ed-window headerbar button:hover { background: {{hover}}; }
window.ed-window headerbar button:active, window.ed-window headerbar button:checked { background: {{active}}; }
.ed-title { font-weight: bold; }  /* GTK loads bold anyway; 600 would load a third font file */
.ed-dirty { color: {{accent}}; font-size: 0.7em; }

textview.ed-view, textview.ed-view > text { background-color: {{bg}}; color: {{fg}}; caret-color: {{accent}}; }
{{ui_font}}
textview.ed-view { {{font}} }
textview.ed-view > text > selection { background-color: {{selection}}; color: {{fg}}; }
textview.ed-view > border, linegutter, scrolledwindow.ed-scroll { background-color: {{bg}}; }

window.ed-window scrollbar, window.ed-window scrollbar trough { background: none; border: none; box-shadow: none; }
window.ed-window scrollbar slider { background-color: {{slider}}; border: none; border-radius: 99px; min-width: 6px; min-height: 6px; }
window.ed-window scrollbar slider:hover, window.ed-window scrollbar slider:active { background-color: {{slider_hover}}; }

.ed-status { background-color: {{chrome}}; color: {{dim}}; border-top: 1px solid {{border}}; padding: 3px 12px; font-size: 0.85em; }

window.ed-window searchbar > revealer > box {
  background-color: {{chrome}}; color: {{chrome_fg}};
  border: none; border-bottom: 1px solid {{border}}; box-shadow: none; padding: 6px 8px;
}
window.ed-window searchbar button { background: none; color: {{chrome_fg}}; border: none; box-shadow: none; border-radius: 8px; }
window.ed-window searchbar button:hover { background: {{hover}}; }
window.ed-window entry {
  background-color: {{field}}; color: {{fg}}; caret-color: {{accent}};
  border: 1px solid {{border}}; border-radius: 8px; box-shadow: none; outline: none; min-height: 28px;
}
window.ed-window entry:focus-within { border-color: {{accent}}; }
window.ed-window entry.error { color: {{error}}; }
window.ed-window entry selection { background-color: {{selection}}; }

popover > contents, popover > arrow { background-color: {{pop}}; color: {{pop_fg}}; border: 1px solid {{border}}; }
popover > contents { border-radius: 12px; padding: 6px; box-shadow: 0 6px 18px {{shadow}}; }
popover modelbutton { color: {{pop_fg}}; border-radius: 8px; padding: 4px 10px; min-height: 28px; }
popover modelbutton:hover, popover modelbutton:selected { background-color: {{pop_hover}}; }
popover modelbutton accelerator { color: {{pop_dim}}; }
popover modelbutton check, popover modelbutton radio { color: {{accent}}; }
popover separator { background-color: {{border}}; }

window.dialog.message, window.dialog.message.background { background-color: {{pop}}; color: {{pop_fg}}; }
window.dialog.message button { background: {{pop_field}}; color: {{pop_fg}}; border: none; box-shadow: none; }
window.dialog.message button:hover { background: {{pop_hover}}; }

tooltip, tooltip.background { background-color: {{pop}}; color: {{pop_fg}}; border: 1px solid {{border}}; }
)CSS";

}  // namespace

std::string style_css(const palette::Colors& p, const PangoFontDescription* font, bool desktop_ui_font) {
  // The chrome uses the editor's font family and weight at the desktop's UI size, so only one
  // font family is loaded. A second (often variable) UI font costs several MB of memory.
  std::string ui_font = desktop_ui_font ? "" : "window.ed-window, popover, tooltip, window.dialog { " + family_css(font) + " font-weight: " + std::to_string(std::clamp((int)pango_font_description_get_weight(font), 100, 1000)) + "; }";
  return fill(kTemplate, {
                             {"bg", to_css(p.bg)},
                             {"fg", to_css(p.fg)},
                             {"chrome_fg", to_css(p.chrome_fg)},
                             {"chrome", to_css(p.chrome_bg)},
                             {"accent", to_css(p.accent)},
                             {"border", to_css(p.border)},
                             {"dim", to_css(p.dim)},
                             {"hover", to_css(mix(p.chrome_bg, p.chrome_fg, 0.10))},
                             {"active", to_css(mix(p.chrome_bg, p.chrome_fg, 0.16))},
                             {"selection", to_css(with_alpha(p.accent, p.dark ? 0.32 : 0.26))},
                             {"slider_hover", to_css(with_alpha(p.fg, 0.45))},
                             {"slider", to_css(with_alpha(p.fg, 0.25))},
                             {"field", to_css(mix(p.bg, p.fg, 0.06))},
                             {"error", p.dark ? "#ff8a80" : "#c62828"},
                             {"pop_fg", to_css(p.popover_fg)},
                             {"pop_hover", to_css(mix(p.popover_bg, p.accent, 0.16))},
                             {"pop_dim", to_css(mix(p.popover_bg, p.popover_fg, 0.5))},
                             {"pop_field", to_css(mix(p.popover_bg, p.popover_fg, 0.08))},
                             {"pop", to_css(p.popover_bg)},
                             {"shadow", p.dark ? "rgba(0,0,0,0.45)" : "rgba(0,0,0,0.15)"},
                             {"font", font_css(font)},
                             {"ui_font", ui_font},
                         });
}

std::string style_desktop_monospace() {
  GSettingsSchemaSource* src = g_settings_schema_source_get_default();
  GSettingsSchema* schema = src ? g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE) : nullptr;
  std::string font;
  if (schema) {
    if (g_settings_schema_has_key(schema, "monospace-font-name")) {
      GSettings* gs = g_settings_new("org.gnome.desktop.interface");
      char* v = g_settings_get_string(gs, "monospace-font-name");
      if (v) font = v;
      g_free(v);
      g_object_unref(gs);
    }
    g_settings_schema_unref(schema);
  }
  return font.empty() ? "Monospace 11" : font;
}
