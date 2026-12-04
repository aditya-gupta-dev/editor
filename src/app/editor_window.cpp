#include "editor_window.hpp"

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <cstring>
#include <memory>
#include <string>

#include "core/line_gutter.hpp"
#include "core/line_view.hpp"
#include "core/text_file.hpp"

namespace {

constexpr const char* kAppName = "Editor";
constexpr int kMaxUndoLevels = 1000;  // bounds undo-history memory on long sessions

}  // namespace

struct EditorWindow {
  GtkWindow* win = nullptr;
  GtkTextView* view = nullptr;
  GtkTextBuffer* buf = nullptr;
  LineGutter* gutter = nullptr;
  GtkWidget* title = nullptr;
  GtkWidget* dirty = nullptr;
  GtkWidget* theme_btn = nullptr;
  GtkWidget* search_bar = nullptr;
  GtkWidget* search_entry = nullptr;
  GtkWidget* status = nullptr;
  GtkWidget* status_pos = nullptr;
  GtkWidget* status_info = nullptr;
  GFile* file = nullptr;
  EditorOptions options;
  PangoFontDescription* font = nullptr;  // copy of the current look's font
  GdkRGBA line_highlight{};
  std::function<void(GtkWindow*)> on_close;
  guint64 revision = 0;  // bumped on every edit; an async save only clears "modified" if unchanged
  bool force_close = false;
  // Async callbacks hold a copy and check it, so they never touch a freed window.
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

namespace {

using E = EditorWindow;
using Then = std::function<void()>;

// Hands freed heap pages back to the OS, e.g. after a big file is replaced or closed.
void release_memory() {
#ifdef __GLIBC__
  malloc_trim(0);
#endif
}

// Runs `fn(e)` later only if the window still exists.
template <typename Fn>
auto guarded(E* e, Fn fn) {
  return [e, alive = e->alive, fn = std::move(fn)](auto&&... args) {
    if (*alive) fn(e, std::forward<decltype(args)>(args)...);
  };
}

// Owning GFile reference that can live inside a std::function.
using FileRef = std::shared_ptr<GFile>;
FileRef file_ref(GFile* f) { return FileRef(G_FILE(g_object_ref(f)), g_object_unref); }

// ------------------------------------------------------------ title & status

std::string display_name(E* e) {
  if (!e->file) return "Untitled";
  char* name = g_file_get_basename(e->file);
  char* shown = name ? g_filename_display_name(name) : nullptr;
  std::string r = shown ? shown : "Untitled";
  g_free(shown);
  g_free(name);
  return r;
}

void update_title(E* e) {
  std::string name = display_name(e);
  bool modified = gtk_text_buffer_get_modified(e->buf);
  gtk_label_set_text(GTK_LABEL(e->title), name.c_str());
  gtk_widget_set_visible(e->dirty, modified);
  char* full = e->file ? g_file_get_parse_name(e->file) : nullptr;
  gtk_widget_set_tooltip_text(e->title, full);
  g_free(full);
  std::string win_title = (modified ? "• " : "") + name + " — " + kAppName;
  gtk_window_set_title(e->win, win_title.c_str());
}

void update_status(E* e) {
  if (!e->options.status_bar) return;
  GtkTextIter ins, s, en;
  gtk_text_buffer_get_iter_at_mark(e->buf, &ins, gtk_text_buffer_get_insert(e->buf));
  // Expanding tabs scans the line; skip that on very long lines (minified files).
  int offset = gtk_text_iter_get_line_offset(&ins);
  int col = offset > 4096 ? offset : text_ops::visual_column(&ins, e->options.text.tab_width);
  char text[96];
  int n = g_snprintf(text, sizeof text, "Ln %d, Col %d", gtk_text_iter_get_line(&ins) + 1, col + 1);
  if (gtk_text_buffer_get_selection_bounds(e->buf, &s, &en))
    g_snprintf(text + n, sizeof text - n, "  ·  %d selected",
               gtk_text_iter_get_offset(&en) - gtk_text_iter_get_offset(&s));
  gtk_label_set_text(GTK_LABEL(e->status_pos), text);
}

// ------------------------------------------------------------ dialogs

void show_error(E* e, const std::string& message, const char* detail) {
  GtkAlertDialog* d = gtk_alert_dialog_new("%s", message.c_str());
  if (detail) gtk_alert_dialog_set_detail(d, detail);
  gtk_alert_dialog_show(d, e->win);
  g_object_unref(d);
}

// Heap-held continuation for GIO-style callbacks.
struct Pending {
  E* e;
  std::shared_ptr<bool> alive;
  Then then;
};

Pending* pending(E* e, Then then = {}) { return new Pending{e, e->alive, std::move(then)}; }

void save(E* e, Then then = {});

void on_confirm_done(GObject* src, GAsyncResult* res, gpointer data) {
  std::unique_ptr<Pending> p(static_cast<Pending*>(data));
  int choice = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, nullptr);
  if (!*p->alive) return;
  if (choice == 1) p->then();
  else if (choice == 2) save(p->e, std::move(p->then));
}

// Runs `then` once unsaved changes are saved or discarded; nothing on Cancel.
void confirm_unsaved(E* e, Then then) {
  if (!gtk_text_buffer_get_modified(e->buf)) {
    then();
    return;
  }
  GtkAlertDialog* d = gtk_alert_dialog_new("Save changes to “%s”?", display_name(e).c_str());
  gtk_alert_dialog_set_detail(d, "Your changes will be lost if you don’t save them.");
  const char* buttons[] = {"Cancel", "Discard", "Save", nullptr};
  gtk_alert_dialog_set_buttons(d, buttons);
  gtk_alert_dialog_set_cancel_button(d, 0);
  gtk_alert_dialog_set_default_button(d, 2);
  gtk_alert_dialog_choose(d, e->win, nullptr, on_confirm_done, pending(e, std::move(then)));
  g_object_unref(d);
}

// ------------------------------------------------------------ file I/O

void set_file(E* e, GFile* file) {
  if (file) g_object_ref(file);
  if (e->file) g_object_unref(e->file);
  e->file = file;
  update_title(e);
}

void set_text(E* e, const char* data, gsize len) {
  gtk_text_buffer_begin_irreversible_action(e->buf);  // loading isn't an undo step
  gtk_text_buffer_set_text(e->buf, data, (int)len);
  gtk_text_buffer_end_irreversible_action(e->buf);
  GtkTextIter start;
  gtk_text_buffer_get_start_iter(e->buf, &start);
  gtk_text_buffer_place_cursor(e->buf, &start);
  gtk_text_buffer_set_modified(e->buf, FALSE);
  gtk_text_view_scroll_mark_onscreen(e->view, gtk_text_buffer_get_insert(e->buf));
  release_memory();  // the previous document's text
}

void load(E* e, GFile* file) {
  FileRef ref = file_ref(file);
  text_file::load(file, guarded(e, [ref](E* e, const char* text, gsize len, bool, const char* error) {
                    if (error) {
                      char* name = g_file_get_parse_name(ref.get());
                      show_error(e, std::string("Can’t open “") + name + "”", error);
                      g_free(name);
                      return;
                    }
                    set_text(e, text, len);  // a missing file opens empty and is created on save
                    set_file(e, ref.get());
                  }));
}

void write_file(E* e, GFile* file, Then then) {
  GtkTextIter s, en;
  gtk_text_buffer_get_bounds(e->buf, &s, &en);
  char* text = gtk_text_buffer_get_text(e->buf, &s, &en, TRUE);
  GBytes* bytes = g_bytes_new_take(text, strlen(text));
  FileRef ref = file_ref(file);
  guint64 revision = e->revision;
  text_file::save(file, bytes, guarded(e, [ref, revision, then = std::move(then)](E* e, const char* error) {
                    if (error) {
                      show_error(e, "Can’t save file", error);
                      return;
                    }
                    set_file(e, ref.get());
                    if (e->revision == revision) gtk_text_buffer_set_modified(e->buf, FALSE);
                    if (then) then();
                  }));
  g_bytes_unref(bytes);
}

void on_save_as_chosen(GObject* src, GAsyncResult* res, gpointer data) {
  std::unique_ptr<Pending> p(static_cast<Pending*>(data));
  GFile* file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(src), res, nullptr);
  if (!file) return;  // dismissed
  if (*p->alive) write_file(p->e, file, std::move(p->then));
  g_object_unref(file);
}

void save_as(E* e, Then then = {}) {
  GtkFileDialog* d = gtk_file_dialog_new();
  gtk_file_dialog_set_title(d, "Save As");
  if (e->file) gtk_file_dialog_set_initial_file(d, e->file);
  else gtk_file_dialog_set_initial_name(d, "untitled.txt");
  gtk_file_dialog_save(d, e->win, nullptr, on_save_as_chosen, pending(e, std::move(then)));
  g_object_unref(d);
}

void save(E* e, Then then) {
  if (e->file) write_file(e, e->file, std::move(then));
  else save_as(e, std::move(then));
}

void open_in(E* e, GFile* file) {
  FileRef ref = file_ref(file);
  confirm_unsaved(e, guarded(e, [ref](E* e) { load(e, ref.get()); }));
}

void on_open_chosen(GObject* src, GAsyncResult* res, gpointer data) {
  std::unique_ptr<Pending> p(static_cast<Pending*>(data));
  GFile* file = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, nullptr);
  if (!file) return;
  if (*p->alive) open_in(p->e, file);
  g_object_unref(file);
}

// ------------------------------------------------------------ find

void find(E* e, bool forward, bool from_selection_start) {
  const char* query = gtk_editable_get_text(GTK_EDITABLE(e->search_entry));
  if (!*query) {
    gtk_widget_remove_css_class(e->search_entry, "error");
    return;
  }
  auto flags = GtkTextSearchFlags(GTK_TEXT_SEARCH_CASE_INSENSITIVE | GTK_TEXT_SEARCH_TEXT_ONLY);
  GtkTextIter s, en, ms, me;
  gtk_text_buffer_get_selection_bounds(e->buf, &s, &en);
  bool found;
  if (forward) {
    GtkTextIter from = from_selection_start ? s : en;
    found = gtk_text_iter_forward_search(&from, query, flags, &ms, &me, nullptr);
    if (!found) {  // wrap around
      gtk_text_buffer_get_start_iter(e->buf, &from);
      found = gtk_text_iter_forward_search(&from, query, flags, &ms, &me, nullptr);
    }
  } else {
    found = gtk_text_iter_backward_search(&s, query, flags, &ms, &me, nullptr);
    if (!found) {
      GtkTextIter end;
      gtk_text_buffer_get_end_iter(e->buf, &end);
      found = gtk_text_iter_backward_search(&end, query, flags, &ms, &me, nullptr);
    }
  }
  if (found) {
    gtk_text_buffer_select_range(e->buf, &ms, &me);
    gtk_text_view_scroll_to_mark(e->view, gtk_text_buffer_get_insert(e->buf), 0.2, FALSE, 0, 0);
    gtk_widget_remove_css_class(e->search_entry, "error");
  } else {
    gtk_widget_add_css_class(e->search_entry, "error");
  }
}

void open_search(E* e) {
  GtkTextIter s, en;
  if (gtk_text_buffer_get_selection_bounds(e->buf, &s, &en) &&
      gtk_text_iter_get_line(&s) == gtk_text_iter_get_line(&en)) {
    char* sel = gtk_text_buffer_get_text(e->buf, &s, &en, FALSE);
    gtk_editable_set_text(GTK_EDITABLE(e->search_entry), sel);
    g_free(sel);
  }
  gtk_search_bar_set_search_mode(GTK_SEARCH_BAR(e->search_bar), TRUE);
  gtk_widget_grab_focus(e->search_entry);
  gtk_editable_select_region(GTK_EDITABLE(e->search_entry), 0, -1);
}

// ------------------------------------------------------------ actions

E* self(gpointer data) { return static_cast<E*>(data); }

void act_new(GSimpleAction*, GVariant*, gpointer data) {
  E* e = self(data);
  confirm_unsaved(e, guarded(e, [](E* e) {
                    set_text(e, "", 0);
                    set_file(e, nullptr);
                  }));
}

void act_open(GSimpleAction*, GVariant*, gpointer data) {
  E* e = self(data);
  GtkFileDialog* d = gtk_file_dialog_new();
  gtk_file_dialog_set_title(d, "Open File");
  if (GFile* parent = e->file ? g_file_get_parent(e->file) : nullptr) {
    gtk_file_dialog_set_initial_folder(d, parent);
    g_object_unref(parent);
  }
  gtk_file_dialog_open(d, e->win, nullptr, on_open_chosen, pending(e));
  g_object_unref(d);
}

void act_save(GSimpleAction*, GVariant*, gpointer data) { save(self(data)); }
void act_save_as(GSimpleAction*, GVariant*, gpointer data) { save_as(self(data)); }
void act_close(GSimpleAction*, GVariant*, gpointer data) { gtk_window_close(self(data)->win); }
void act_find(GSimpleAction*, GVariant*, gpointer data) { open_search(self(data)); }

void act_find_next(GSimpleAction*, GVariant*, gpointer data) {
  E* e = self(data);
  if (!*gtk_editable_get_text(GTK_EDITABLE(e->search_entry))) open_search(e);
  else find(e, true, false);
}

void act_find_prev(GSimpleAction*, GVariant*, gpointer data) {
  E* e = self(data);
  if (!*gtk_editable_get_text(GTK_EDITABLE(e->search_entry))) open_search(e);
  else find(e, false, false);
}

const GActionEntry kActions[] = {
    {"new", act_new, nullptr, nullptr, nullptr, {}},
    {"open", act_open, nullptr, nullptr, nullptr, {}},
    {"save", act_save, nullptr, nullptr, nullptr, {}},
    {"save-as", act_save_as, nullptr, nullptr, nullptr, {}},
    {"close", act_close, nullptr, nullptr, nullptr, {}},
    {"find", act_find, nullptr, nullptr, nullptr, {}},
    {"find-next", act_find_next, nullptr, nullptr, nullptr, {}},
    {"find-prev", act_find_prev, nullptr, nullptr, nullptr, {}},
};

// ------------------------------------------------------------ signals

gboolean on_view_key(GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, gpointer data) {
  E* e = self(data);
  return text_ops::handle_key(e->view, keyval, state, e->options.text);
}

gboolean on_search_key(GtkEventControllerKey*, guint keyval, guint, GdkModifierType state, gpointer data) {
  if ((keyval != GDK_KEY_Return && keyval != GDK_KEY_KP_Enter) || !(state & GDK_SHIFT_MASK)) return FALSE;
  find(self(data), false, false);
  return TRUE;
}

void on_mark_set(GtkTextBuffer* buf, GtkTextIter*, GtkTextMark* mark, gpointer data) {
  if (mark == gtk_text_buffer_get_insert(buf)) update_status(self(data));
}

void on_changed(GtkTextBuffer*, gpointer data) {
  E* e = self(data);
  e->revision++;
  update_status(e);
}

void on_modified_changed(GtkTextBuffer*, gpointer data) { update_title(self(data)); }
void on_search_changed(GtkSearchEntry*, gpointer data) { find(self(data), true, true); }
void on_search_next(GtkSearchEntry*, gpointer data) { find(self(data), true, false); }
void on_search_prev(GtkSearchEntry*, gpointer data) { find(self(data), false, false); }

void on_search_mode(GtkSearchBar* bar, GParamSpec*, gpointer data) {
  if (!gtk_search_bar_get_search_mode(bar)) gtk_widget_grab_focus(GTK_WIDGET(self(data)->view));
}

gboolean on_drop(GtkDropTarget*, const GValue* value, double, double, gpointer data) {
  if (!G_VALUE_HOLDS(value, G_TYPE_FILE)) return FALSE;
  open_in(self(data), G_FILE(g_value_get_object(value)));
  return TRUE;
}

gboolean on_close_request(GtkWindow*, gpointer data) {
  E* e = self(data);
  if (e->force_close || !gtk_text_buffer_get_modified(e->buf)) {
    if (e->on_close) e->on_close(e->win);
    return FALSE;
  }
  confirm_unsaved(e, guarded(e, [](E* e) {
                    e->force_close = true;
                    gtk_window_close(e->win);
                  }));
  return TRUE;
}

void on_destroy(GtkWidget* win, gpointer data) {
  E* e = self(data);
  *e->alive = false;
  g_object_set_data(G_OBJECT(win), "editor-window", nullptr);
  if (e->file) g_object_unref(e->file);
  if (e->font) pango_font_description_free(e->font);
  delete e;
  release_memory();
}

// ------------------------------------------------------------ construction

GtkWidget* icon_button(const char* icon, const char* action, const char* tooltip) {
  GtkWidget* b = gtk_button_new_from_icon_name(icon);
  if (action) gtk_actionable_set_action_name(GTK_ACTIONABLE(b), action);
  if (tooltip) gtk_widget_set_tooltip_text(b, tooltip);
  return b;
}

GtkWidget* build_header(E* e, const EditorParams& p) {
  GtkWidget* header = gtk_header_bar_new();
  gtk_header_bar_pack_start(GTK_HEADER_BAR(header), icon_button("document-open-symbolic", "win.open", "Open (Ctrl+O)"));

  GtkWidget* title_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
  e->title = gtk_label_new("Untitled");
  gtk_label_set_ellipsize(GTK_LABEL(e->title), PANGO_ELLIPSIZE_MIDDLE);
  gtk_label_set_single_line_mode(GTK_LABEL(e->title), TRUE);
  gtk_widget_add_css_class(e->title, "ed-title");
  e->dirty = gtk_label_new("●");
  gtk_widget_add_css_class(e->dirty, "ed-dirty");
  gtk_widget_set_tooltip_text(e->dirty, "Unsaved changes");
  gtk_box_append(GTK_BOX(title_box), e->title);
  gtk_box_append(GTK_BOX(title_box), e->dirty);
  gtk_header_bar_set_title_widget(GTK_HEADER_BAR(header), title_box);

  if (p.menu) {
    GtkWidget* menu_btn = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_btn), "open-menu-symbolic");
    gtk_menu_button_set_primary(GTK_MENU_BUTTON(menu_btn), TRUE);
    // The popover and its items are built on first open, not with every window (~0.7 MB).
    gtk_menu_button_set_create_popup_func(
        GTK_MENU_BUTTON(menu_btn),
        [](GtkMenuButton* b, gpointer menu) {
          if (!gtk_menu_button_get_menu_model(b)) gtk_menu_button_set_menu_model(b, G_MENU_MODEL(menu));
        },
        g_object_ref(p.menu), g_object_unref);
    gtk_widget_set_tooltip_text(menu_btn, "Menu (F10)");
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), menu_btn);
  }
  if (p.theme_action) {
    e->theme_btn = icon_button("weather-clear-night-symbolic", p.theme_action, nullptr);
    gtk_header_bar_pack_end(GTK_HEADER_BAR(header), e->theme_btn);
  }
  gtk_header_bar_pack_end(GTK_HEADER_BAR(header), icon_button("document-save-symbolic", "win.save", "Save (Ctrl+S)"));
  return header;
}

GtkWidget* build_search(E* e) {
  e->search_entry = gtk_search_entry_new();
  gtk_widget_set_hexpand(e->search_entry, TRUE);
  g_object_set(e->search_entry, "placeholder-text", "Find", nullptr);
  GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
  gtk_widget_set_size_request(box, 420, -1);
  gtk_box_append(GTK_BOX(box), e->search_entry);
  gtk_box_append(GTK_BOX(box), icon_button("go-up-symbolic", "win.find-prev", "Previous (Shift+Enter)"));
  gtk_box_append(GTK_BOX(box), icon_button("go-down-symbolic", "win.find-next", "Next (Enter)"));
  e->search_bar = gtk_search_bar_new();
  gtk_search_bar_set_child(GTK_SEARCH_BAR(e->search_bar), box);
  gtk_search_bar_connect_entry(GTK_SEARCH_BAR(e->search_bar), GTK_EDITABLE(e->search_entry));
  gtk_search_bar_set_show_close_button(GTK_SEARCH_BAR(e->search_bar), TRUE);

  GtkEventController* keys = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
  g_signal_connect(keys, "key-pressed", G_CALLBACK(on_search_key), e);
  gtk_widget_add_controller(e->search_entry, keys);
  g_signal_connect(e->search_entry, "search-changed", G_CALLBACK(on_search_changed), e);
  g_signal_connect(e->search_entry, "activate", G_CALLBACK(on_search_next), e);
  g_signal_connect(e->search_entry, "next-match", G_CALLBACK(on_search_next), e);
  g_signal_connect(e->search_entry, "previous-match", G_CALLBACK(on_search_prev), e);
  g_signal_connect(e->search_bar, "notify::search-mode-enabled", G_CALLBACK(on_search_mode), e);
  return e->search_bar;
}

GtkWidget* build_editor(E* e) {
  e->view = GTK_TEXT_VIEW(line_view_new());
  e->buf = gtk_text_view_get_buffer(e->view);
  gtk_text_buffer_set_max_undo_levels(e->buf, kMaxUndoLevels);
  gtk_widget_add_css_class(GTK_WIDGET(e->view), "ed-view");
  gtk_text_view_set_left_margin(e->view, 6);
  gtk_text_view_set_right_margin(e->view, 12);
  gtk_text_view_set_top_margin(e->view, 6);
  gtk_text_view_set_bottom_margin(e->view, 48);
  e->gutter = LINE_GUTTER(line_gutter_new(e->view));
  gtk_text_view_set_gutter(e->view, GTK_TEXT_WINDOW_LEFT, GTK_WIDGET(e->gutter));

  g_signal_connect(e->buf, "modified-changed", G_CALLBACK(on_modified_changed), e);
  g_signal_connect(e->buf, "changed", G_CALLBACK(on_changed), e);
  g_signal_connect(e->buf, "mark-set", G_CALLBACK(on_mark_set), e);
  GtkEventController* keys = gtk_event_controller_key_new();
  gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
  g_signal_connect(keys, "key-pressed", G_CALLBACK(on_view_key), e);
  gtk_widget_add_controller(GTK_WIDGET(e->view), keys);

  GtkWidget* scroller = gtk_scrolled_window_new();
  gtk_widget_add_css_class(scroller, "ed-scroll");
  gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), GTK_WIDGET(e->view));
  gtk_widget_set_vexpand(scroller, TRUE);
  return scroller;
}

GtkWidget* build_status(E* e) {
  e->status = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
  gtk_widget_add_css_class(e->status, "ed-status");
  e->status_pos = gtk_label_new("");
  e->status_info = gtk_label_new("");
  gtk_widget_set_hexpand(e->status_info, TRUE);
  gtk_widget_set_halign(e->status_info, GTK_ALIGN_END);
  gtk_box_append(GTK_BOX(e->status), e->status_pos);
  gtk_box_append(GTK_BOX(e->status), e->status_info);
  return e->status;
}

void set_tabs(E* e, const PangoFontDescription* font) {
  std::string spaces(e->options.text.tab_width, ' ');
  PangoLayout* l = gtk_widget_create_pango_layout(GTK_WIDGET(e->view), spaces.c_str());
  if (font) pango_layout_set_font_description(l, font);
  int width = 0;
  pango_layout_get_size(l, &width, nullptr);
  g_object_unref(l);
  PangoTabArray* tabs = pango_tab_array_new_with_positions(1, FALSE, PANGO_TAB_LEFT, width);
  gtk_text_view_set_tabs(e->view, tabs);
  pango_tab_array_free(tabs);
}

}  // namespace

EditorWindow* editor_window_new(const EditorParams& p) {
  auto* e = new EditorWindow();
  e->on_close = p.on_close;
  GtkWidget* win = gtk_application_window_new(p.app);
  e->win = GTK_WINDOW(win);
  g_object_set_data(G_OBJECT(win), "editor-window", e);
  gtk_widget_add_css_class(win, "ed-window");
  gtk_window_set_default_size(e->win, p.width, p.height);
  if (p.maximized) gtk_window_maximize(e->win);

  gtk_window_set_titlebar(e->win, build_header(e, p));
  GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
  gtk_box_append(GTK_BOX(vbox), build_search(e));
  gtk_box_append(GTK_BOX(vbox), build_editor(e));
  gtk_box_append(GTK_BOX(vbox), build_status(e));
  gtk_window_set_child(e->win, vbox);

  g_action_map_add_action_entries(G_ACTION_MAP(win), kActions, G_N_ELEMENTS(kActions), e);

  GtkDropTarget* drop = gtk_drop_target_new(G_TYPE_FILE, GDK_ACTION_COPY);
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(drop), GTK_PHASE_CAPTURE);  // before the view's text drop
  g_signal_connect(drop, "drop", G_CALLBACK(on_drop), e);
  gtk_widget_add_controller(win, GTK_EVENT_CONTROLLER(drop));

  g_signal_connect(win, "close-request", G_CALLBACK(on_close_request), e);
  g_signal_connect(win, "destroy", G_CALLBACK(on_destroy), e);

  editor_window_set_options(e, e->options);
  update_title(e);
  gtk_widget_grab_focus(GTK_WIDGET(e->view));
  return e;
}

EditorWindow* editor_window_from(GtkWindow* window) {
  return window ? static_cast<EditorWindow*>(g_object_get_data(G_OBJECT(window), "editor-window")) : nullptr;
}

GtkWindow* editor_window_gtk(EditorWindow* e) { return e->win; }

void editor_window_load(EditorWindow* e, GFile* file) { open_in(e, file); }

void editor_window_set_options(EditorWindow* e, const EditorOptions& o) {
  bool tabs_changed = o.text.tab_width != e->options.text.tab_width;
  e->options = o;
  gtk_widget_set_visible(GTK_WIDGET(e->gutter), o.line_numbers);
  gtk_text_view_set_wrap_mode(e->view, o.word_wrap ? GTK_WRAP_WORD_CHAR : GTK_WRAP_NONE);
  gtk_widget_set_visible(e->status, o.status_bar);
  std::string info = (o.text.insert_spaces ? "Spaces: " : "Tab Size: ") + std::to_string(o.text.tab_width);
  gtk_label_set_text(GTK_LABEL(e->status_info), info.c_str());
  line_view_set_highlight(LINE_VIEW(e->view), o.highlight_line, &e->line_highlight);
  if (tabs_changed) set_tabs(e, e->font);
  update_status(e);
}

void editor_window_set_look(EditorWindow* e, const EditorLook& look) {
  if (e->font) pango_font_description_free(e->font);
  e->font = look.font ? pango_font_description_copy(look.font) : nullptr;
  e->line_highlight = look.line_highlight;
  line_gutter_set_style(e->gutter, look.font, &look.line_number, &look.line_number_current);
  line_view_set_highlight(LINE_VIEW(e->view), e->options.highlight_line, &e->line_highlight);
  set_tabs(e, e->font);
  if (e->theme_btn) {
    gtk_button_set_icon_name(GTK_BUTTON(e->theme_btn), look.dark ? "weather-clear-night-symbolic" : "weather-clear-symbolic");
    gtk_widget_set_tooltip_text(e->theme_btn, look.dark ? "Switch to light theme (Ctrl+Shift+L)"
                                                        : "Switch to dark theme (Ctrl+Shift+L)");
  }
}
