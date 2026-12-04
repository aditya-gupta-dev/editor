#include "palette.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <unordered_map>

namespace palette {
namespace {

using ColorMap = std::unordered_map<std::string, std::string>;
constexpr size_t npos = std::string::npos;
const ColorMap kEmpty;
const GdkRGBA kWhite = {1, 1, 1, 1};
const GdkRGBA kBlack = {0, 0, 0, 1};

// ---------------------------------------------------------------- helpers

std::string trim(const std::string& s) {
  size_t a = s.find_first_not_of(" \t\r\n");
  if (a == npos) return {};
  size_t b = s.find_last_not_of(" \t\r\n");
  return s.substr(a, b - a + 1);
}

bool starts_with(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

std::string path_join(const char* a, const char* b, const char* c = nullptr) {
  char* p = g_build_filename(a, b, c, nullptr);
  std::string s(p);
  g_free(p);
  return s;
}

std::string read_file(const std::string& path) {
  char* data = nullptr;
  gsize len = 0;
  if (!g_file_get_contents(path.c_str(), &data, &len, nullptr)) return {};
  std::string s(data, len);
  g_free(data);
  return s;
}

std::string strip_comments(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '*') {
      size_t end = s.find("*/", i + 2);
      i = end == npos ? s.size() : end + 2;
      out += ' ';
    } else {
      out += s[i++];
    }
  }
  return out;
}

GdkRGBA hex(const char* s) {
  GdkRGBA c{};
  gdk_rgba_parse(&c, s);
  return c;
}

GdkRGBA flatten(const GdkRGBA& c, const GdkRGBA& base) {  // composite a translucent color over base
  if (c.alpha >= 0.999f) return c;
  GdkRGBA r = mix(base, with_alpha(c, 1.0), c.alpha);
  r.alpha = 1.0f;
  return r;
}

double lum(const GdkRGBA& c) { return 0.2126 * c.red + 0.7152 * c.green + 0.0722 * c.blue; }

bool same(const GdkRGBA& a, const GdkRGBA& b) {
  return std::abs(a.red - b.red) < 0.004f && std::abs(a.green - b.green) < 0.004f &&
         std::abs(a.blue - b.blue) < 0.004f;
}

GdkRGBA default_accent() { return hex("#7c6fd8"); }

// ------------------------------------------------------ gtk.css parsing

struct CssColors {
  ColorMap base, light, dark;  // outside media blocks / prefers-color-scheme: light / dark
};

CssColors parse_css_colors(const std::string& s) {
  enum Ctx { BASE, LIGHT, DARK, OTHER };
  CssColors out;
  std::vector<Ctx> stack;
  for (size_t i = 0, n = s.size(); i < n;) {
    char c = s[i];
    if (c == '@' && s.compare(i, 6, "@media") == 0) {
      size_t brace = s.find('{', i);
      if (brace == npos) break;
      std::string head = s.substr(i, brace - i);
      Ctx ctx = OTHER;
      if (head.find("prefers-color-scheme") != npos)
        ctx = head.find("dark") != npos ? DARK : head.find("light") != npos ? LIGHT : OTHER;
      stack.push_back(ctx);
      i = brace + 1;
      continue;
    }
    if (c == '@' && s.compare(i, 13, "@define-color") == 0) {
      size_t semi = s.find(';', i);
      if (semi == npos) break;
      std::string decl = trim(s.substr(i + 13, semi - i - 13));
      size_t sp = decl.find_first_of(" \t\r\n");
      Ctx ctx = stack.empty() ? BASE : stack.back();
      ColorMap* map = ctx == BASE ? &out.base : ctx == LIGHT ? &out.light : ctx == DARK ? &out.dark : nullptr;
      if (map && sp != npos) (*map)[decl.substr(0, sp)] = trim(decl.substr(sp));
      i = semi + 1;
      continue;
    }
    if (c == '{') stack.push_back(OTHER);
    else if (c == '}' && !stack.empty()) stack.pop_back();
    ++i;
  }
  return out;
}

// Reads a CSS file and the local files it @imports (pywal/wallust templates do this).
void load_css_tree(const std::string& path, std::string& out, std::vector<std::string>& files, int depth) {
  if (depth > 4 || std::find(files.begin(), files.end(), path) != files.end()) return;
  std::string s = read_file(path);
  if (s.empty()) return;
  files.push_back(path);
  s = strip_comments(s);

  char* dir = g_path_get_dirname(path.c_str());
  for (size_t pos = 0; (pos = s.find("@import", pos)) != npos;) {
    size_t semi = s.find(';', pos);
    if (semi == npos) break;
    std::string target = trim(s.substr(pos + 7, semi - pos - 7));
    pos = semi + 1;
    if (starts_with(target, "url(")) target = trim(target.substr(4, target.find(')') - 4));
    if (!target.empty() && (target[0] == '"' || target[0] == '\'')) {
      size_t close = target.find(target[0], 1);
      if (close == npos) continue;
      target = target.substr(1, close - 1);
    }
    if (starts_with(target, "file://")) {
      char* p = g_filename_from_uri(target.c_str(), nullptr, nullptr);
      if (!p) continue;
      target = p;
      g_free(p);
    } else if (target.empty() || target.find("://") != npos) {
      continue;  // resource:// and the like
    } else if (!g_path_is_absolute(target.c_str())) {
      target = path_join(dir, target.c_str());
    }
    load_css_tree(target, out, files, depth + 1);
  }
  g_free(dir);
  out += s;
  out += '\n';
}

// Resolves @references and alpha() against a scheme's map, then the base map.
struct Resolver {
  const ColorMap* primary;
  const ColorMap* base;

  const std::string* lookup(const std::string& name) const {
    for (const ColorMap* m : {primary, base}) {
      auto it = m->find(name);
      if (it != m->end()) return &it->second;
    }
    return nullptr;
  }

  bool color(const std::string& expr, GdkRGBA& out, int depth = 0) const {
    std::string e = trim(expr);
    if (depth > 8 || e.empty()) return false;
    if (e[0] == '@') {
      const std::string* v = lookup(e.substr(1));
      return v && color(*v, out, depth + 1);
    }
    if (starts_with(e, "alpha(") && e.back() == ')') {
      std::string inner = e.substr(6, e.size() - 7);
      size_t comma = inner.rfind(',');
      if (comma == npos || !color(inner.substr(0, comma), out, depth + 1)) return false;
      out.alpha *= (float)g_ascii_strtod(trim(inner.substr(comma + 1)).c_str(), nullptr);
      return true;
    }
    return gdk_rgba_parse(&out, e.c_str());
  }

  bool get(std::initializer_list<const char*> names, GdkRGBA& out) const {
    for (const char* n : names) {
      const std::string* v = lookup(n);
      if (v && color(*v, out)) return true;
    }
    return false;
  }
};

// Builds a palette from libadwaita, GTK3 or Material color names.
bool colors_from(const Resolver& r, Colors& p) {
  if (!r.get({"window_bg_color", "theme_bg_color", "bg_color", "view_bg_color", "background"}, p.bg)) return false;
  if (!r.get({"window_fg_color", "theme_fg_color", "fg_color", "view_fg_color", "on_background"}, p.fg)) return false;
  p.bg = flatten(p.bg, kBlack);
  p.fg = flatten(p.fg, p.bg);
  bool dark = lum(p.bg) < 0.5;

  if (!r.get({"accent_color", "accent_bg_color", "theme_selected_bg_color", "selected_bg_color", "primary"}, p.accent))
    p.accent = dark ? mix(default_accent(), kWhite, 0.35) : default_accent();
  p.accent = flatten(p.accent, p.bg);

  if (!r.get({"headerbar_bg_color", "surface_container_low"}, p.chrome_bg) || same(flatten(p.chrome_bg, p.bg), p.bg))
    p.chrome_bg = mix(p.bg, p.fg, dark ? 0.045 : 0.035);
  p.chrome_bg = flatten(p.chrome_bg, p.bg);
  if (!r.get({"headerbar_fg_color"}, p.chrome_fg)) p.chrome_fg = p.fg;
  p.chrome_fg = flatten(p.chrome_fg, p.chrome_bg);

  if (!r.get({"accent_fg_color", "theme_selected_fg_color", "on_primary"}, p.accent_fg))
    p.accent_fg = lum(p.accent) > 0.5 ? kBlack : kWhite;
  p.accent_fg = flatten(p.accent_fg, p.accent);

  if (!r.get({"popover_bg_color", "dialog_bg_color", "surface_container_high"}, p.popover_bg))
    p.popover_bg = mix(p.bg, p.fg, dark ? 0.08 : 0.03);
  p.popover_bg = flatten(p.popover_bg, p.bg);
  if (!r.get({"popover_fg_color", "dialog_fg_color"}, p.popover_fg)) p.popover_fg = p.fg;
  p.popover_fg = flatten(p.popover_fg, p.popover_bg);

  if (!r.get({"outline_variant", "borders"}, p.border)) p.border = mix(p.bg, p.fg, 0.12);
  p.border = flatten(p.border, p.bg);

  p.dark = dark;
  if (std::abs(lum(p.accent) - lum(p.bg)) < 0.22) p.accent = mix(p.accent, p.fg, 0.45);  // keep it readable
  p.dim = mix(p.bg, p.fg, 0.38);
  p.line_hl = mix(p.bg, p.accent, dark ? 0.075 : 0.07);
  return true;
}

// A neutral palette tinted with an accent, for a scheme the desktop doesn't provide.
Colors synth(bool dark, GdkRGBA accent) {
  GdkRGBA base = dark ? hex("#18181b") : hex("#fafafa");
  GdkRGBA fg = dark ? hex("#e4e4e7") : hex("#26262a");
  accent = with_alpha(accent, 1.0);
  if (dark && lum(accent) < 0.45) accent = mix(accent, kWhite, 0.45);
  if (!dark && lum(accent) > 0.5) accent = mix(accent, kBlack, 0.45);
  ColorMap m = {
      {"window_bg_color", to_css(mix(base, accent, dark ? 0.06 : 0.035))},
      {"window_fg_color", to_css(fg)},
      {"accent_color", to_css(accent)},
  };
  Colors p{};
  colors_from(Resolver{&m, &kEmpty}, p);
  return p;
}

bool from_css(const CssColors& cc, Set& set) {
  Colors pl{}, pd{};
  bool okl = !cc.light.empty() && colors_from(Resolver{&cc.light, &cc.base}, pl) && !pl.dark;
  bool okd = !cc.dark.empty() && colors_from(Resolver{&cc.dark, &cc.base}, pd) && pd.dark;

  if (!okl && !okd) {
    Colors p{};
    if (colors_from(Resolver{&cc.base, &kEmpty}, p)) {
      (p.dark ? pd : pl) = p;
      (p.dark ? okd : okl) = true;
    } else {
      GdkRGBA accent;  // only an accent is customized: tint the neutral palettes with it
      if (!Resolver{&cc.base, &kEmpty}.get({"accent_color", "accent_bg_color", "theme_selected_bg_color"}, accent))
        return false;
      set.light = synth(false, accent);
      set.dark = synth(true, accent);
      return true;
    }
  }
  set.single_scheme = (okl && okd) ? -1 : (okd ? 1 : 0);
  set.light = okl ? pl : synth(false, pd.accent);
  set.dark = okd ? pd : synth(true, pl.accent);
  return true;
}

// pywal: one scheme; the most saturated of color1..color6 is the accent.
bool from_pywal(const std::string& path, Set& set) {
  std::string js = read_file(path);
  if (js.empty()) return false;
  auto field = [&](const std::string& key) -> std::string {
    size_t p = js.find("\"" + key + "\"");
    if (p == npos || (p = js.find(':', p)) == npos) return {};
    size_t q1 = js.find('"', p), q2 = q1 == npos ? npos : js.find('"', q1 + 1);
    return q2 == npos ? std::string() : js.substr(q1 + 1, q2 - q1 - 1);
  };
  ColorMap m = {{"window_bg_color", field("background")}, {"window_fg_color", field("foreground")}};
  double best = -1;
  for (int i = 1; i <= 6; i++) {
    GdkRGBA c;
    std::string v = field("color" + std::to_string(i));
    if (v.empty() || !gdk_rgba_parse(&c, v.c_str())) continue;
    double sat = std::max({c.red, c.green, c.blue}) - std::min({c.red, c.green, c.blue});
    if (sat > best) {
      best = sat;
      m["accent_color"] = v;
    }
  }
  Colors p{};
  if (!colors_from(Resolver{&m, &kEmpty}, p)) return false;
  (p.dark ? set.dark : set.light) = p;
  (p.dark ? set.light : set.dark) = synth(!p.dark, p.accent);
  set.single_scheme = p.dark ? 1 : 0;
  return true;
}

}  // namespace

GdkRGBA mix(const GdkRGBA& a, const GdkRGBA& b, double t) {
  GdkRGBA c;
  c.red = (float)(a.red + (b.red - a.red) * t);
  c.green = (float)(a.green + (b.green - a.green) * t);
  c.blue = (float)(a.blue + (b.blue - a.blue) * t);
  c.alpha = (float)(a.alpha + (b.alpha - a.alpha) * t);
  return c;
}

GdkRGBA with_alpha(GdkRGBA c, double alpha) {
  c.alpha = (float)alpha;
  return c;
}

std::string to_css(const GdkRGBA& c) {
  char* s = gdk_rgba_to_string(&c);
  std::string r(s);
  g_free(s);
  return r;
}

Set load() {
  Set set;
  const char* cfg = g_get_user_config_dir();
  std::string gtk4 = path_join(cfg, "gtk-4.0", "gtk.css");
  std::string gtk3 = path_join(cfg, "gtk-3.0", "gtk.css");
  std::string wal = path_join(g_get_user_cache_dir(), "wal", "colors.json");
  set.files = {gtk4, gtk3, wal};

  for (const std::string& path : {gtk4, gtk3}) {
    std::string text;
    std::vector<std::string> files;
    load_css_tree(path, text, files, 0);
    if (text.empty()) continue;
    for (const auto& f : files)
      if (std::find(set.files.begin(), set.files.end(), f) == set.files.end()) set.files.push_back(f);
    if (from_css(parse_css_colors(text), set)) {
      set.source = path;
      return set;
    }
  }
  if (from_pywal(wal, set)) {
    set.source = wal;
    return set;
  }
  set.light = synth(false, default_accent());
  set.dark = synth(true, default_accent());
  set.source = "built-in";
  return set;
}

void dump(const Set& set) {
  g_printerr("palette: %s (single scheme: %d)\n", set.source.c_str(), set.single_scheme);
  for (const Colors* p : {&set.light, &set.dark}) {
    g_printerr("  %s bg %s fg %s chrome %s accent %s border %s line %s\n", p == &set.light ? "light" : "dark ",
               to_css(p->bg).c_str(), to_css(p->fg).c_str(), to_css(p->chrome_bg).c_str(),
               to_css(p->accent).c_str(), to_css(p->border).c_str(), to_css(p->line_hl).c_str());
  }
}

}  // namespace palette
