#include "line_gutter.hpp"

struct _LineGutter {
  GtkWidget parent_instance;
  GtkTextView* view;        // owns the gutter, so no reference is held
  PangoFontDescription* font;
  PangoLayout* layout;      // reused between frames; dropped when the style changes
  GdkRGBA number, current;
  int digits;
  int char_width;           // -1 until measured
  int cursor_line;
};

G_DEFINE_TYPE(LineGutter, line_gutter, GTK_TYPE_WIDGET)

static constexpr int kPadLeft = 14;
static constexpr int kPadRight = 12;

static int digits_for(int lines) {
  int d = 1;
  while (lines >= 10) {
    lines /= 10;
    d++;
  }
  return d < 2 ? 2 : d;
}

static int cursor_line(GtkTextBuffer* buf) {
  GtkTextIter it;
  gtk_text_buffer_get_iter_at_mark(buf, &it, gtk_text_buffer_get_insert(buf));
  return gtk_text_iter_get_line(&it);
}

static PangoLayout* get_layout(LineGutter* self) {
  if (!self->layout) {
    self->layout = gtk_widget_create_pango_layout(GTK_WIDGET(self), nullptr);
    if (self->font) pango_layout_set_font_description(self->layout, self->font);
  }
  return self->layout;
}

static void drop_layout(LineGutter* self) {
  g_clear_object(&self->layout);
  self->char_width = -1;
}

static void line_gutter_measure(GtkWidget* widget, GtkOrientation orientation, int, int* min, int* nat,
                                int* min_baseline, int* nat_baseline) {
  LineGutter* self = LINE_GUTTER(widget);
  *min = *nat = 0;
  *min_baseline = *nat_baseline = -1;
  if (orientation != GTK_ORIENTATION_HORIZONTAL || !self->view) return;
  if (self->char_width < 0) {
    PangoLayout* l = get_layout(self);
    pango_layout_set_text(l, "0", 1);
    pango_layout_get_pixel_size(l, &self->char_width, nullptr);
  }
  self->digits = digits_for(gtk_text_buffer_get_line_count(gtk_text_view_get_buffer(self->view)));
  *min = *nat = self->digits * self->char_width + kPadLeft + kPadRight;
}

static void line_gutter_snapshot(GtkWidget* widget, GtkSnapshot* snapshot) {
  LineGutter* self = LINE_GUTTER(widget);
  GtkTextView* view = self->view;
  if (!view) return;
  GtkTextBuffer* buf = gtk_text_view_get_buffer(view);
  int current = cursor_line(buf);
  self->cursor_line = current;

  GdkRectangle vis;
  gtk_text_view_get_visible_rect(view, &vis);
  int bottom = vis.y + vis.height;
  int width = gtk_widget_get_width(widget);

  graphene_rect_t clip;
  graphene_rect_init(&clip, 0, 0, (float)width, (float)gtk_widget_get_height(widget));
  gtk_snapshot_push_clip(snapshot, &clip);

  PangoLayout* layout = get_layout(self);
  GtkTextIter it;
  int top = 0;
  gtk_text_view_get_line_at_y(view, &it, vis.y, &top);
  char num[16];

  for (;;) {
    int y = 0, h = 0;
    gtk_text_view_get_line_yrange(view, &it, &y, &h);
    if (y >= bottom) break;
    int line = gtk_text_iter_get_line(&it);
    int len = g_snprintf(num, sizeof num, "%d", line + 1);
    pango_layout_set_text(layout, num, len);
    int lw = 0;
    pango_layout_get_pixel_size(layout, &lw, nullptr);
    int wy = 0;
    gtk_text_view_buffer_to_window_coords(view, GTK_TEXT_WINDOW_LEFT, 0, y, nullptr, &wy);

    graphene_point_t pt;
    graphene_point_init(&pt, (float)(width - kPadRight - lw), (float)wy);
    gtk_snapshot_save(snapshot);
    gtk_snapshot_translate(snapshot, &pt);
    gtk_snapshot_append_layout(snapshot, layout, line == current ? &self->current : &self->number);
    gtk_snapshot_restore(snapshot);

    // forward_line() returns FALSE both when it stays on the last line and when
    // it lands on an empty last line; only the first case ends the loop.
    if (!gtk_text_iter_forward_line(&it) && gtk_text_iter_get_line(&it) == line) break;
  }
  gtk_snapshot_pop(snapshot);
}

static void line_gutter_css_changed(GtkWidget* widget, GtkCssStyleChange* change) {
  GTK_WIDGET_CLASS(line_gutter_parent_class)->css_changed(widget, change);
  drop_layout(LINE_GUTTER(widget));  // font options or scale may have changed
}

static void line_gutter_finalize(GObject* object) {
  LineGutter* self = LINE_GUTTER(object);
  drop_layout(self);
  if (self->font) pango_font_description_free(self->font);
  G_OBJECT_CLASS(line_gutter_parent_class)->finalize(object);
}

static void line_gutter_class_init(LineGutterClass* klass) {
  G_OBJECT_CLASS(klass)->finalize = line_gutter_finalize;
  GtkWidgetClass* wc = GTK_WIDGET_CLASS(klass);
  wc->measure = line_gutter_measure;
  wc->snapshot = line_gutter_snapshot;
  wc->css_changed = line_gutter_css_changed;
  gtk_widget_class_set_css_name(wc, "linegutter");
}

static void line_gutter_init(LineGutter* self) {
  self->view = nullptr;
  self->font = nullptr;
  self->layout = nullptr;
  self->digits = 2;
  self->char_width = -1;
  self->cursor_line = -1;
  self->number = GdkRGBA{0.5f, 0.5f, 0.5f, 1.0f};
  self->current = GdkRGBA{0.9f, 0.9f, 0.9f, 1.0f};
}

static void on_buffer_changed(GtkTextBuffer* buf, gpointer data) {
  LineGutter* self = LINE_GUTTER(data);
  if (digits_for(gtk_text_buffer_get_line_count(buf)) != self->digits) gtk_widget_queue_resize(GTK_WIDGET(self));
  else gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void on_mark_set(GtkTextBuffer* buf, GtkTextIter*, GtkTextMark* mark, gpointer data) {
  LineGutter* self = LINE_GUTTER(data);
  if (mark == gtk_text_buffer_get_insert(buf) && cursor_line(buf) != self->cursor_line)
    gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void on_adjustment(GtkAdjustment*, gpointer data) { gtk_widget_queue_draw(GTK_WIDGET(data)); }

static void connect_adjustment(GtkTextView* view, GParamSpec*, gpointer data) {
  GtkAdjustment* adj = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view));
  if (!adj) return;
  g_signal_connect_object(adj, "value-changed", G_CALLBACK(on_adjustment), data, GConnectFlags(0));
  g_signal_connect_object(adj, "changed", G_CALLBACK(on_adjustment), data, GConnectFlags(0));
}

GtkWidget* line_gutter_new(GtkTextView* view) {
  LineGutter* self = LINE_GUTTER(g_object_new(LINE_TYPE_GUTTER, nullptr));
  self->view = view;
  GtkTextBuffer* buf = gtk_text_view_get_buffer(view);
  g_signal_connect_object(buf, "changed", G_CALLBACK(on_buffer_changed), self, GConnectFlags(0));
  g_signal_connect_object(buf, "mark-set", G_CALLBACK(on_mark_set), self, GConnectFlags(0));
  g_signal_connect_object(view, "notify::vadjustment", G_CALLBACK(connect_adjustment), self, GConnectFlags(0));
  connect_adjustment(view, nullptr, self);
  return GTK_WIDGET(self);
}

void line_gutter_set_style(LineGutter* self, const PangoFontDescription* font, const GdkRGBA* number,
                           const GdkRGBA* current) {
  if (self->font) pango_font_description_free(self->font);
  self->font = font ? pango_font_description_copy(font) : nullptr;
  if (number) self->number = *number;
  if (current) self->current = *current;
  drop_layout(self);
  gtk_widget_queue_resize(GTK_WIDGET(self));
}
