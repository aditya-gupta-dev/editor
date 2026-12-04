# Editor

A small, fast text editor for Linux that takes its colors from your desktop.
On Hyprland with matugen/wallust/pywal it follows your wallpaper's palette,
light and dark, every time it opens (and live when the palette changes).

Built with GTK 4 and C++17. Nothing else is needed.

## Build

Requirements: a C++17 compiler, `make`, `pkg-config`, and the GTK 4 (≥ 4.12)
development files: `gtk4` on Arch, `libgtk-4-dev` on Debian/Ubuntu, `gtk4-devel` on Fedora.

```sh
make            # builds ./editor
make install    # installs to ~/.local (binary, launcher entry, icon)
make uninstall
```

After `make install`, "Editor" shows up in your app launcher. Make sure
`~/.local/bin` is in your `PATH` if you want to run `editor` from a terminal.

## Use

```sh
editor                 # empty window
editor notes.txt a.cpp # one window per file; a missing file is created on save
```

You can also drag a file onto the window.

| Keys | Action |
|---|---|
| Ctrl+N / Ctrl+Shift+N | New / New window |
| Ctrl+O, Ctrl+S, Ctrl+Shift+S | Open, Save, Save as |
| Ctrl+F, Enter / Shift+Enter, Ctrl+G | Find, next / previous |
| Ctrl+Z, Ctrl+Shift+Z | Undo, redo |
| Tab / Shift+Tab | Indent / unindent (works on selected lines) |
| Ctrl+D | Duplicate line or selection |
| Ctrl+Shift+K | Delete line |
| Alt+Up / Alt+Down | Move line up / down |
| Ctrl+ + / Ctrl+ - / Ctrl+0 | Zoom in / out / reset |
| Alt+Z | Word wrap |
| Ctrl+Shift+L | Toggle light/dark for this session |
| Ctrl+W, Ctrl+Q | Close window, quit |

Everything else is in the menu (F10): line numbers, current-line highlight,
status bar, theme (Follow System / Light / Dark), indentation, and font.
Settings are kept in `~/.config/editor/settings.ini`.

It renders on the CPU by default, which keeps it around 50 MB (about 20 MB of
it unique to the editor; the rest is GTK libraries shared with other apps).
GPU rendering loads the graphics drivers and roughly doubles that; turn it on
with `gpu_rendering=true` in the settings file, or `GSK_RENDERER=ngl editor`.

## Where the colors come from

In this order: `~/.config/gtk-4.0/gtk.css`, then `~/.config/gtk-3.0/gtk.css`
(their `@define-color` values, including `prefers-color-scheme` light/dark blocks
and `@import`-ed files), then `~/.cache/wal/colors.json`, then a built-in palette.
Light or dark follows the desktop's color-scheme setting. Run with
`EDITOR_DEBUG_THEME=1` to print what was picked up.

## Layout

`src/core/` holds standalone modules. Each depends only on GTK/GLib, and none
includes another (`make check` verifies this), so any of them can be copied
into another project:

| Module | What it does |
|---|---|
| `palette` | reads the desktop's light/dark colors |
| `color_scheme` | desktop light/dark preference; can force one |
| `file_watch` | debounced file-change notifications |
| `line_gutter` | line-number gutter for any `GtkTextView` |
| `line_view` | `GtkTextView` with current-line highlight |
| `text_ops` | auto-indent, indent, duplicate/move/delete lines |
| `text_file` | async UTF-8 file load/save |

`src/app/` is the editor itself: settings, stylesheet, the window, and `main.cpp`,
which wires the modules together.
