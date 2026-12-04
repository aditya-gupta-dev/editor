#include "line_view.hpp"

struct _LineView {
  GtkTextView parent_instance;
  bool highlight;
  GdkRGBA color;
  int cursor_line;
  GtkTextBuffer* buffer;  // the buffer whose signals we're connected to
};

G_DEFINE_TYPE(LineView, line_view, GTK_TYPE_TEXT_VIEW)

static int cursor_line(GtkTextBuffer* buf) {
  GtkTextIter it;
  gtk_text_buffer_get_iter_at_mark(buf, &it, gtk_text_buffer_get_insert(buf));
  return gtk_text_iter_get_line(&it);
}

// Redraw when the highlighted line changes, or the selection appears/disappears.
static void on_mark_set(GtkTextBuffer* buf, GtkTextIter*, GtkTextMark* mark, gpointer data) {
  LineView* self = LINE_VIEW(data);
  if (!self->highlight) return;
  if (mark != gtk_text_buffer_get_insert(buf) && mark != gtk_text_buffer_get_selection_bound(buf)) return;
  int line = gtk_text_buffer_get_has_selection(buf) ? -1 : cursor_line(buf);
  if (line == self->cursor_line) return;
  self->cursor_line = line;
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void track_buffer(LineView* self) {
  GtkTextBuffer* buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(self));
  if (buf == self->buffer) return;
  if (self->buffer) g_signal_handlers_disconnect_by_data(self->buffer, self);
  self->buffer = buf;
  g_signal_connect(buf, "mark-set", G_CALLBACK(on_mark_set), self);
  self->cursor_line = -2;
}

static void on_buffer_notify(GObject*, GParamSpec*, gpointer data) { track_buffer(LINE_VIEW(data)); }

static void line_view_snapshot_layer(GtkTextView* tv, GtkTextViewLayer layer, GtkSnapshot* snapshot) {
  LineView* self = LINE_VIEW(tv);
  if (layer == GTK_TEXT_VIEW_LAYER_BELOW_TEXT && self->highlight) {
    GtkTextBuffer* buf = gtk_text_view_get_buffer(tv);
    if (!gtk_text_buffer_get_has_selection(buf)) {
      // This layer is drawn in buffer coordinates.
      GtkTextIter it;
      gtk_text_buffer_get_iter_at_mark(buf, &it, gtk_text_buffer_get_insert(buf));
      int y = 0, h = 0;
      gtk_text_view_get_line_yrange(tv, &it, &y, &h);
      GdkRectangle vis;
      gtk_text_view_get_visible_rect(tv, &vis);
      graphene_rect_t r;
      graphene_rect_init(&r, (float)vis.x, (float)y, (float)vis.width, (float)h);
      gtk_snapshot_append_color(snapshot, &self->color, &r);
    }
  }
  GtkTextViewClass* parent = GTK_TEXT_VIEW_CLASS(line_view_parent_class);
  if (parent->snapshot_layer) parent->snapshot_layer(tv, layer, snapshot);
}

static void line_view_dispose(GObject* object) {
  LineView* self = LINE_VIEW(object);
  if (self->buffer) {
    g_signal_handlers_disconnect_by_data(self->buffer, self);
    self->buffer = nullptr;
  }
  G_OBJECT_CLASS(line_view_parent_class)->dispose(object);
}

static void line_view_class_init(LineViewClass* klass) {
  G_OBJECT_CLASS(klass)->dispose = line_view_dispose;
  GTK_TEXT_VIEW_CLASS(klass)->snapshot_layer = line_view_snapshot_layer;
}

static void line_view_init(LineView* self) {
  self->highlight = false;
  self->color = GdkRGBA{0.5f, 0.5f, 0.5f, 0.1f};
  self->cursor_line = -2;
  self->buffer = nullptr;
  g_signal_connect(self, "notify::buffer", G_CALLBACK(on_buffer_notify), self);
  track_buffer(self);
}

GtkWidget* line_view_new() { return GTK_WIDGET(g_object_new(LINE_TYPE_VIEW, nullptr)); }

void line_view_set_highlight(LineView* self, bool enabled, const GdkRGBA* color) {
  self->highlight = enabled;
  if (color) self->color = *color;
  self->cursor_line = -2;
  gtk_widget_queue_draw(GTK_WIDGET(self));
}
