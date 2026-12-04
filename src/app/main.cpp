// Editor: a small, fast text editor that takes its colors from the desktop.
//
// This file wires the standalone modules together: settings, desktop palette,
// light/dark scheme, stylesheet, and editor windows.

#include <gtk/gtk.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "app/editor_window.hpp"
#include "app/settings.hpp"
#include "app/style.hpp"
#include "core/color_scheme.hpp"
#include "core/file_watch.hpp"
#include "core/palette.hpp"

namespace {

constexpr const char* kAppId = "local.editor.Editor";
constexpr const char* kAppName = "Editor";

struct App {
  GtkApplication* app = nullptr;
  Settings settings;
  palette::Set colors;
  GtkCssProvider* css = nullptr;
  GMenuModel* menu = nullptr;
  GSimpleAction* theme_action = nullptr;
  std::unique_ptr<FileWatch> watch;
  std::string desktop_font;
  double zoom = 0;     // points added to the font size (Ctrl +/-), not saved
  int session_scheme = -1;  // header toggle: 0 light, 1 dark for this session; -1 use the setting
  bool dark = false;
};

App A;

template <typename Fn>
void for_each_editor(Fn fn) {
  for (GList* l = gtk_application_get_windows(A.app); l; l = l->next)
    if (EditorWindow* e = editor_window_from(GTK_WINDOW(l->data))) fn(e);
}

// ------------------------------------------------------------ appearance

PangoFontDescription* editor_font() {
  const std::string& name = A.settings.font.empty() ? A.desktop_font : A.settings.font;
  PangoFontDescription* d = pango_font_description_from_string(name.c_str());
  if (!pango_font_description_get_family(d)) pango_font_description_set_family(d, "monospace");
  double size = pango_font_description_get_size(d) / (double)PANGO_SCALE;
  if (size <= 0) size = 11;
  size = std::clamp(size + A.zoom, 6.0, 96.0);
  if (pango_font_description_get_size_is_absolute(d)) pango_font_description_set_absolute_size(d, size * PANGO_SCALE);
  else pango_font_description_set_size(d, (int)(size * PANGO_SCALE));
  return d;
}

EditorOptions editor_options() {
  const Settings& s = A.settings;
  EditorOptions o;
  o.line_numbers = s.line_numbers;
  o.highlight_line = s.highlight_line;
  o.word_wrap = s.word_wrap;
  o.status_bar = s.status_bar;
  o.text.tab_width = s.tab_width;
  o.text.insert_spaces = s.insert_spaces;
  o.text.auto_indent = s.auto_indent;
  return o;
}

const palette::Colors& current_colors() { return A.dark ? A.colors.dark : A.colors.light; }

EditorLook current_look(const PangoFontDescription* font) {
  const palette::Colors& c = current_colors();
  EditorLook look;
  look.font = font;
  look.line_number = c.dim;
  look.line_number_current = c.accent;
  look.line_highlight = c.line_hl;
  look.dark = A.dark;
  return look;
}

// Picks light or dark, regenerates the stylesheet, and restyles every window.
void apply_appearance() {
  if (A.session_scheme >= 0) {
    A.dark = A.session_scheme == 1;
    color_scheme::force(A.session_scheme);
  } else if (A.settings.theme == ThemeMode::System) {
    color_scheme::force(-1);
    int pref = color_scheme::desktop_preference();
    A.dark = pref >= 0 ? pref == 1 : A.colors.single_scheme == 1;
  } else {
    A.dark = A.settings.theme == ThemeMode::Dark;
    color_scheme::force(A.dark ? 1 : 0);
  }
  PangoFontDescription* font = editor_font();
  gtk_css_provider_load_from_string(A.css, style_css(current_colors(), font, A.settings.desktop_ui_font).c_str());
  EditorLook look = current_look(font);
  for_each_editor([&](EditorWindow* e) { editor_window_set_look(e, look); });
  pango_font_description_free(font);
}

void apply_options() {
  EditorOptions o = editor_options();
  for_each_editor([&](EditorWindow* e) { editor_window_set_options(e, o); });
}

void reload_palette() {
  A.colors = palette::load();
  A.watch->set_paths(A.colors.files);
  apply_appearance();
}

void on_desktop_changed(GtkSettings*, GParamSpec*, gpointer) {
  if (color_scheme::applying() || A.settings.theme != ThemeMode::System || A.session_scheme >= 0) return;
  color_scheme::capture();
  apply_appearance();
}

// ------------------------------------------------------------ windows

void remember_size(GtkWindow* w) {
  A.settings.maximized = gtk_window_is_maximized(w);
  if (!A.settings.maximized) gtk_window_get_default_size(w, &A.settings.win_width, &A.settings.win_height);
  A.settings.save();
}

EditorWindow* new_window() {
  EditorParams p;
  p.app = A.app;
  p.menu = A.menu;
  p.theme_action = "app.toggle-theme";
  p.width = A.settings.win_width;
  p.height = A.settings.win_height;
  p.maximized = A.settings.maximized;
  p.on_close = remember_size;
  EditorWindow* e = editor_window_new(p);
  editor_window_set_options(e, editor_options());
  PangoFontDescription* font = editor_font();
  editor_window_set_look(e, current_look(font));
  pango_font_description_free(font);
  return e;
}

GMenuModel* build_menu() {
  GMenu* menu = g_menu_new();
  auto section = [&](std::initializer_list<std::pair<const char*, const char*>> items) {
    GMenu* s = g_menu_new();
    for (const auto& [label, action] : items) g_menu_append(s, label, action);
    g_menu_append_section(menu, nullptr, G_MENU_MODEL(s));
    g_object_unref(s);
  };
  section({{"New", "win.new"}, {"New Window", "app.new-window"}, {"Open…", "win.open"}, {"Save", "win.save"},
           {"Save As…", "win.save-as"}});
  section({{"Find…", "win.find"}});
  section({{"Line Numbers", "app.line-numbers"}, {"Highlight Current Line", "app.highlight-line"},
           {"Word Wrap", "app.word-wrap"}, {"Status Bar", "app.status-bar"}});

  GMenu* look = g_menu_new();
  GMenu* theme = g_menu_new();
  g_menu_append(theme, "Follow System", "app.theme::system");
  g_menu_append(theme, "Light", "app.theme::light");
  g_menu_append(theme, "Dark", "app.theme::dark");
  g_menu_append_submenu(look, "Theme", G_MENU_MODEL(theme));
  g_object_unref(theme);

  GMenu* indent = g_menu_new();
  GMenu* opts = g_menu_new();
  g_menu_append(opts, "Auto Indent", "app.auto-indent");
  g_menu_append(opts, "Indent with Spaces", "app.insert-spaces");
  g_menu_append_section(indent, nullptr, G_MENU_MODEL(opts));
  g_object_unref(opts);
  GMenu* widths = g_menu_new();
  g_menu_append(widths, "Tab Width 2", "app.tab-width::2");
  g_menu_append(widths, "Tab Width 4", "app.tab-width::4");
  g_menu_append(widths, "Tab Width 8", "app.tab-width::8");
  g_menu_append_section(indent, nullptr, G_MENU_MODEL(widths));
  g_object_unref(widths);
  g_menu_append_submenu(look, "Indentation", G_MENU_MODEL(indent));
  g_object_unref(indent);
  g_menu_append(look, "Font…", "app.font");
  g_menu_append_section(menu, nullptr, G_MENU_MODEL(look));
  g_object_unref(look);

  section({{"Quit", "app.quit"}});
  return G_MENU_MODEL(menu);
}

// ------------------------------------------------------------ app actions

struct BoolSetting {
  const char* action;
  bool Settings::*field;
};

const BoolSetting kBoolSettings[] = {
    {"line-numbers", &Settings::line_numbers}, {"highlight-line", &Settings::highlight_line},
    {"word-wrap", &Settings::word_wrap},       {"status-bar", &Settings::status_bar},
    {"auto-indent", &Settings::auto_indent},   {"insert-spaces", &Settings::insert_spaces},
};

void on_bool_setting(GSimpleAction* action, GVariant* value, gpointer data) {
  auto* bs = static_cast<const BoolSetting*>(data);
  g_simple_action_set_state(action, value);
  A.settings.*(bs->field) = g_variant_get_boolean(value);
  A.settings.save();
  apply_options();
}

void on_theme_mode(GSimpleAction* action, GVariant* value, gpointer) {
  g_simple_action_set_state(action, value);
  A.settings.theme = theme_mode_from(g_variant_get_string(value, nullptr));
  A.session_scheme = -1;
  A.settings.save();
  apply_appearance();
}

void on_tab_width(GSimpleAction* action, GVariant* value, gpointer) {
  g_simple_action_set_state(action, value);
  A.settings.tab_width = std::clamp(atoi(g_variant_get_string(value, nullptr)), 1, 16);
  A.settings.save();
  apply_options();
}

// Flips light/dark for this session only, so the next launch follows the saved
// choice (by default: the desktop). The Theme menu sets the saved choice.
void act_toggle_theme(GSimpleAction*, GVariant*, gpointer) {
  A.session_scheme = A.dark ? 0 : 1;
  apply_appearance();
}

void on_font_chosen(GObject* src, GAsyncResult* res, gpointer) {
  PangoFontDescription* desc = gtk_font_dialog_choose_font_finish(GTK_FONT_DIALOG(src), res, nullptr);
  if (!desc) return;
  char* s = pango_font_description_to_string(desc);
  A.settings.font = s;
  g_free(s);
  pango_font_description_free(desc);
  A.zoom = 0;
  A.settings.save();
  apply_appearance();
}

void act_font(GSimpleAction*, GVariant*, gpointer) {
  GtkFontDialog* d = gtk_font_dialog_new();
  gtk_font_dialog_set_title(d, "Editor Font");
  PangoFontDescription* current = editor_font();
  gtk_font_dialog_choose_font(d, gtk_application_get_active_window(A.app), current, nullptr, on_font_chosen, nullptr);
  pango_font_description_free(current);
  g_object_unref(d);
}

void zoom_by(double delta) {
  A.zoom = delta == 0 ? 0 : A.zoom + delta;
  apply_appearance();
}

void act_zoom_in(GSimpleAction*, GVariant*, gpointer) { zoom_by(1); }
void act_zoom_out(GSimpleAction*, GVariant*, gpointer) { zoom_by(-1); }
void act_zoom_reset(GSimpleAction*, GVariant*, gpointer) { zoom_by(0); }
void act_new_window(GSimpleAction*, GVariant*, gpointer) { gtk_window_present(editor_window_gtk(new_window())); }

void act_quit(GSimpleAction*, GVariant*, gpointer) {
  // Copy first: closing removes windows from the application's list.
  GList* windows = g_list_copy(gtk_application_get_windows(A.app));
  for (GList* l = windows; l; l = l->next) gtk_window_close(GTK_WINDOW(l->data));
  g_list_free(windows);
}

const GActionEntry kAppActions[] = {
    {"toggle-theme", act_toggle_theme, nullptr, nullptr, nullptr, {}},
    {"font", act_font, nullptr, nullptr, nullptr, {}},
    {"zoom-in", act_zoom_in, nullptr, nullptr, nullptr, {}},
    {"zoom-out", act_zoom_out, nullptr, nullptr, nullptr, {}},
    {"zoom-reset", act_zoom_reset, nullptr, nullptr, nullptr, {}},
    {"new-window", act_new_window, nullptr, nullptr, nullptr, {}},
    {"quit", act_quit, nullptr, nullptr, nullptr, {}},
};

struct Accel {
  const char* action;
  const char* keys[3];
};

const Accel kAccels[] = {
    {"win.new", {"<Ctrl>n"}},
    {"app.new-window", {"<Ctrl><Shift>n"}},
    {"win.open", {"<Ctrl>o"}},
    {"win.save", {"<Ctrl>s"}},
    {"win.save-as", {"<Ctrl><Shift>s"}},
    {"win.close", {"<Ctrl>w"}},
    {"app.quit", {"<Ctrl>q"}},
    {"win.find", {"<Ctrl>f"}},
    {"win.find-next", {"<Ctrl>g", "F3"}},
    {"win.find-prev", {"<Ctrl><Shift>g", "<Shift>F3"}},
    {"app.word-wrap", {"<Alt>z"}},
    {"app.toggle-theme", {"<Ctrl><Shift>l"}},
    {"app.zoom-in", {"<Ctrl>plus", "<Ctrl>equal"}},
    {"app.zoom-out", {"<Ctrl>minus"}},
    {"app.zoom-reset", {"<Ctrl>0"}},
};

void add_actions() {
  GActionMap* map = G_ACTION_MAP(A.app);
  g_action_map_add_action_entries(map, kAppActions, G_N_ELEMENTS(kAppActions), nullptr);

  for (const BoolSetting& bs : kBoolSettings) {
    GSimpleAction* a = g_simple_action_new_stateful(bs.action, nullptr, g_variant_new_boolean(A.settings.*(bs.field)));
    g_signal_connect(a, "change-state", G_CALLBACK(on_bool_setting), const_cast<BoolSetting*>(&bs));
    g_action_map_add_action(map, G_ACTION(a));
    g_object_unref(a);
  }

  A.theme_action = g_simple_action_new_stateful("theme", G_VARIANT_TYPE_STRING,
                                                g_variant_new_string(theme_mode_name(A.settings.theme)));
  g_signal_connect(A.theme_action, "change-state", G_CALLBACK(on_theme_mode), nullptr);
  g_action_map_add_action(map, G_ACTION(A.theme_action));

  std::string tw = std::to_string(A.settings.tab_width);
  GSimpleAction* tab = g_simple_action_new_stateful("tab-width", G_VARIANT_TYPE_STRING, g_variant_new_string(tw.c_str()));
  g_signal_connect(tab, "change-state", G_CALLBACK(on_tab_width), nullptr);
  g_action_map_add_action(map, G_ACTION(tab));
  g_object_unref(tab);

  for (const Accel& a : kAccels) gtk_application_set_accels_for_action(A.app, a.action, a.keys);
}

// ------------------------------------------------------------ lifecycle

void on_startup(GApplication*, gpointer) {
  g_set_application_name(kAppName);
  gtk_window_set_default_icon_name(kAppId);

  A.desktop_font = style_desktop_monospace();
  color_scheme::capture();
  A.colors = palette::load();
  if (g_getenv("EDITOR_DEBUG_THEME")) palette::dump(A.colors);

  A.css = gtk_css_provider_new();
  gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(A.css),
                                             GTK_STYLE_PROVIDER_PRIORITY_USER + 1);
  A.menu = build_menu();
  add_actions();

  // Stay in sync with the desktop: palette files (wallpaper changes) and light/dark switches.
  A.watch = std::make_unique<FileWatch>(reload_palette);
  A.watch->set_paths(A.colors.files);
  GtkSettings* gs = gtk_settings_get_default();
#if GTK_CHECK_VERSION(4, 20, 0)
  g_signal_connect(gs, "notify::gtk-interface-color-scheme", G_CALLBACK(on_desktop_changed), nullptr);
#endif
  g_signal_connect(gs, "notify::gtk-theme-name", G_CALLBACK(on_desktop_changed), nullptr);
  apply_appearance();
}

void on_shutdown(GApplication*, gpointer) {
  A.watch.reset();
  g_clear_object(&A.theme_action);
  g_clear_object(&A.menu);
  g_clear_object(&A.css);
}

void on_activate(GApplication*, gpointer) { gtk_window_present(editor_window_gtk(new_window())); }

void on_open(GApplication*, GFile** files, int n, const char*, gpointer) {
  for (int i = 0; i < n; i++) {
    EditorWindow* e = new_window();
    editor_window_load(e, files[i]);
    gtk_window_present(editor_window_gtk(e));
  }
}

}  // namespace

int main(int argc, char** argv) {
#ifdef __GLIBC__
  mallopt(M_ARENA_MAX, 2);  // GTK's worker threads would otherwise each get their own heap
#endif
  A.settings.load();
  // The CPU renderer skips loading the GPU drivers, which are most of a GTK 4 app's memory.
  // An explicit GSK_RENDERER in the environment still wins. Broadway has its own renderer.
  const char* backend = g_getenv("GDK_BACKEND");
  if (!A.settings.gpu_rendering && !(backend && strstr(backend, "broadway")))
    g_setenv("GSK_RENDERER", "cairo", FALSE);
  A.app = gtk_application_new(kAppId, G_APPLICATION_HANDLES_OPEN);
  g_signal_connect(A.app, "startup", G_CALLBACK(on_startup), nullptr);
  g_signal_connect(A.app, "shutdown", G_CALLBACK(on_shutdown), nullptr);
  g_signal_connect(A.app, "activate", G_CALLBACK(on_activate), nullptr);
  g_signal_connect(A.app, "open", G_CALLBACK(on_open), nullptr);
  int status = g_application_run(G_APPLICATION(A.app), argc, argv);
  g_object_unref(A.app);
  return status;
}
