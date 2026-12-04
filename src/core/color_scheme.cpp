#include "color_scheme.hpp"

#include <gtk/gtk.h>

#include <cstring>
#include <string>
#include <vector>

namespace color_scheme {
namespace {

int s_scheme = 0;          // GtkInterfaceColorScheme reported by the desktop
std::string s_theme;       // gtk-theme-name reported by the desktop
bool s_applying = false;
int s_forced = -1;

std::string path_join(const char* a, const char* b, const char* c = nullptr) {
  char* p = g_build_filename(a, b, c, nullptr);
  std::string s(p);
  g_free(p);
  return s;
}

bool ends_with_ci(const std::string& s, const char* suffix) {
  size_t n = strlen(suffix);
  return s.size() >= n && g_ascii_strncasecmp(s.c_str() + s.size() - n, suffix, n) == 0;
}

std::string gnome_interface(const char* key) {
  GSettingsSchemaSource* src = g_settings_schema_source_get_default();
  GSettingsSchema* schema = src ? g_settings_schema_source_lookup(src, "org.gnome.desktop.interface", TRUE) : nullptr;
  if (!schema) return {};
  bool has = g_settings_schema_has_key(schema, key);
  g_settings_schema_unref(schema);
  if (!has) return {};
  GSettings* gs = g_settings_new("org.gnome.desktop.interface");
  char* v = g_settings_get_string(gs, key);
  std::string r = v ? v : "";
  g_free(v);
  g_object_unref(gs);
  return r;
}

bool theme_exists(const std::string& name) {
  if (name.empty()) return false;
  std::vector<std::string> dirs = {path_join(g_get_user_data_dir(), "themes"), path_join(g_get_home_dir(), ".themes")};
  for (const char* const* d = g_get_system_data_dirs(); *d; d++) dirs.push_back(path_join(*d, "themes"));
  for (const auto& d : dirs)
    if (g_file_test(path_join(d.c_str(), name.c_str(), "gtk-4.0").c_str(), G_FILE_TEST_IS_DIR)) return true;
  return false;
}

std::string theme_variant(const std::string& name, bool dark) {
  bool named_dark = ends_with_ci(name, "-dark") || ends_with_ci(name, "_dark");
  if (!dark && named_dark && theme_exists(name.substr(0, name.size() - 5))) return name.substr(0, name.size() - 5);
  if (dark && !named_dark) {
    for (const char* suffix : {"-dark", "-Dark"})
      if (theme_exists(name + suffix)) return name + suffix;
  }
  return name;
}

}  // namespace

void capture() {
  GtkSettings* gs = gtk_settings_get_default();
  if (!gs) return;
#if GTK_CHECK_VERSION(4, 20, 0)
  int scheme = 0;
  g_object_get(gs, "gtk-interface-color-scheme", &scheme, nullptr);
  s_scheme = scheme;
#endif
  char* theme = nullptr;
  g_object_get(gs, "gtk-theme-name", &theme, nullptr);
  s_theme = theme ? theme : "";
  g_free(theme);
}

int desktop_preference() {
#if GTK_CHECK_VERSION(4, 20, 0)
  if (s_scheme == GTK_INTERFACE_COLOR_SCHEME_DARK) return 1;
  if (s_scheme == GTK_INTERFACE_COLOR_SCHEME_LIGHT) return 0;
#endif
  std::string pref = gnome_interface("color-scheme");
  if (pref == "prefer-dark") return 1;
  if (pref == "prefer-light") return 0;
  char* low = g_ascii_strdown(s_theme.c_str(), -1);
  bool dark_theme = strstr(low, "dark") != nullptr;
  g_free(low);
  return dark_theme ? 1 : -1;
}

void force(int mode) {
  GtkSettings* gs = gtk_settings_get_default();
  if (!gs || mode == s_forced) return;
  s_applying = true;
  if (mode < 0) {
#if GTK_CHECK_VERSION(4, 20, 0)
    gtk_settings_reset_property(gs, "gtk-interface-color-scheme");
#else
    gtk_settings_reset_property(gs, "gtk-application-prefer-dark-theme");
#endif
    gtk_settings_reset_property(gs, "gtk-theme-name");
  } else {
    bool dark = mode == 1;
#if GTK_CHECK_VERSION(4, 20, 0)
    g_object_set(gs, "gtk-interface-color-scheme",
                 dark ? GTK_INTERFACE_COLOR_SCHEME_DARK : GTK_INTERFACE_COLOR_SCHEME_LIGHT, nullptr);
#else
    g_object_set(gs, "gtk-application-prefer-dark-theme", dark, nullptr);
#endif
    std::string theme = theme_variant(s_theme, dark);
    if (!theme.empty()) g_object_set(gs, "gtk-theme-name", theme.c_str(), nullptr);
  }
  s_applying = false;
  s_forced = mode;
  if (mode < 0) capture();
}

bool applying() { return s_applying; }

}  // namespace color_scheme
