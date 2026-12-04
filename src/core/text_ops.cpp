#include "text_ops.hpp"

#include <string>

namespace text_ops {
namespace {

std::string text_between(GtkTextBuffer* b, const GtkTextIter* s, const GtkTextIter* e) {
  char* t = gtk_text_buffer_get_text(b, s, e, TRUE);
  std::string r(t);
  g_free(t);
  return r;
}

void line_start(GtkTextBuffer* b, int line, GtkTextIter* it) { gtk_text_buffer_get_iter_at_line(b, it, line); }

void line_end(GtkTextBuffer* b, int line, GtkTextIter* it) {
  gtk_text_buffer_get_iter_at_line(b, it, line);
  if (!gtk_text_iter_ends_line(it)) gtk_text_iter_forward_to_line_end(it);
}

// Lines touched by the selection (or the cursor line). A selection ending at
// column 0 doesn't include that line.
void selected_lines(GtkTextBuffer* b, int* first, int* last) {
  GtkTextIter s, e;
  gtk_text_buffer_get_selection_bounds(b, &s, &e);
  *first = gtk_text_iter_get_line(&s);
  *last = gtk_text_iter_get_line(&e);
  if (*last > *first && gtk_text_iter_get_line_offset(&e) == 0) (*last)--;
}

std::string indent_unit(const Options& o) { return o.insert_spaces ? std::string(o.tab_width, ' ') : "\t"; }

void scroll_to_cursor(GtkTextView* v) {
  gtk_text_view_scroll_mark_onscreen(v, gtk_text_buffer_get_insert(gtk_text_view_get_buffer(v)));
}

}  // namespace

int visual_column(const GtkTextIter* it, int tab_width) {
  GtkTextIter p = *it;
  gtk_text_iter_set_line_offset(&p, 0);
  int col = 0;
  for (; gtk_text_iter_compare(&p, it) < 0; gtk_text_iter_forward_char(&p))
    col += gtk_text_iter_get_char(&p) == '\t' ? tab_width - col % tab_width : 1;
  return col;
}

void newline(GtkTextView* v, const Options& o) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  gtk_text_buffer_begin_user_action(b);
  gtk_text_buffer_delete_selection(b, TRUE, TRUE);

  GtkTextIter ins;
  gtk_text_buffer_get_iter_at_mark(b, &ins, gtk_text_buffer_get_insert(b));
  GtkTextIter ls = ins;
  gtk_text_iter_set_line_offset(&ls, 0);

  std::string ws;  // leading whitespace up to the cursor
  for (GtkTextIter p = ls; gtk_text_iter_compare(&p, &ins) < 0; gtk_text_iter_forward_char(&p)) {
    gunichar c = gtk_text_iter_get_char(&p);
    if (c != ' ' && c != '\t') break;
    ws += (char)c;
  }
  gunichar prev = 0;  // last non-blank character before the cursor
  for (GtkTextIter p = ins; gtk_text_iter_compare(&p, &ls) > 0;) {
    gtk_text_iter_backward_char(&p);
    gunichar c = gtk_text_iter_get_char(&p);
    if (c == ' ' || c == '\t') continue;
    prev = c;
    break;
  }
  gunichar next = gtk_text_iter_get_char(&ins);
  bool opens = prev == '{' || prev == '(' || prev == '[';
  bool pair = (prev == '{' && next == '}') || (prev == '(' && next == ')') || (prev == '[' && next == ']');

  std::string text = "\n" + ws + (opens ? indent_unit(o) : "");
  gtk_text_buffer_insert(b, &ins, text.c_str(), -1);
  if (pair) {  // put the closing bracket on its own line, cursor stays in between
    GtkTextMark* m = gtk_text_buffer_create_mark(b, nullptr, &ins, TRUE);
    std::string tail = "\n" + ws;
    gtk_text_buffer_insert(b, &ins, tail.c_str(), -1);
    gtk_text_buffer_get_iter_at_mark(b, &ins, m);
    gtk_text_buffer_place_cursor(b, &ins);
    gtk_text_buffer_delete_mark(b, m);
  }
  gtk_text_buffer_end_user_action(b);
  scroll_to_cursor(v);
}

void indent_lines(GtkTextView* v, const Options& o, bool indent) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  int first, last;
  selected_lines(b, &first, &last);
  std::string unit = indent_unit(o);
  gtk_text_buffer_begin_user_action(b);
  for (int l = first; l <= last; l++) {
    GtkTextIter it;
    line_start(b, l, &it);
    if (indent) {
      if (first != last && gtk_text_iter_ends_line(&it)) continue;  // leave blank lines alone
      gtk_text_buffer_insert(b, &it, unit.c_str(), -1);
      continue;
    }
    GtkTextIter end = it;
    if (gtk_text_iter_get_char(&end) == '\t') gtk_text_iter_forward_char(&end);
    else
      for (int n = 0; n < o.tab_width && gtk_text_iter_get_char(&end) == ' '; n++) gtk_text_iter_forward_char(&end);
    if (!gtk_text_iter_equal(&it, &end)) gtk_text_buffer_delete(b, &it, &end);
  }
  gtk_text_buffer_end_user_action(b);
}

void tab(GtkTextView* v, const Options& o) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  GtkTextIter s, e;
  if (gtk_text_buffer_get_selection_bounds(b, &s, &e) && gtk_text_iter_get_line(&s) != gtk_text_iter_get_line(&e)) {
    indent_lines(v, o, true);
    return;
  }
  gtk_text_buffer_begin_user_action(b);
  gtk_text_buffer_delete_selection(b, TRUE, TRUE);
  GtkTextIter ins;
  gtk_text_buffer_get_iter_at_mark(b, &ins, gtk_text_buffer_get_insert(b));
  std::string t = "\t";
  if (o.insert_spaces) t.assign(o.tab_width - visual_column(&ins, o.tab_width) % o.tab_width, ' ');
  gtk_text_buffer_insert(b, &ins, t.c_str(), -1);
  gtk_text_buffer_end_user_action(b);
  scroll_to_cursor(v);
}

void duplicate(GtkTextView* v) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  GtkTextIter s, e;
  gtk_text_buffer_begin_user_action(b);
  if (gtk_text_buffer_get_selection_bounds(b, &s, &e)) {
    std::string t = text_between(b, &s, &e);
    int start = gtk_text_iter_get_offset(&e);
    gtk_text_buffer_insert(b, &e, t.c_str(), -1);
    GtkTextIter ns, ne;
    gtk_text_buffer_get_iter_at_offset(b, &ns, start);
    gtk_text_buffer_get_iter_at_offset(b, &ne, start + (int)g_utf8_strlen(t.c_str(), -1));
    gtk_text_buffer_select_range(b, &ns, &ne);
  } else {
    int line = gtk_text_iter_get_line(&s);
    GtkTextIter ls, le;
    line_start(b, line, &ls);
    line_end(b, line, &le);
    std::string t = text_between(b, &ls, &le) + "\n";
    gtk_text_buffer_insert(b, &ls, t.c_str(), -1);
    GtkTextIter cur;  // drop the selection the insert opened up
    gtk_text_buffer_get_iter_at_mark(b, &cur, gtk_text_buffer_get_insert(b));
    gtk_text_buffer_place_cursor(b, &cur);
  }
  gtk_text_buffer_end_user_action(b);
  scroll_to_cursor(v);
}

void delete_lines(GtkTextView* v) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  int first, last;
  selected_lines(b, &first, &last);
  GtkTextIter s, e;
  line_start(b, first, &s);
  if (last + 1 < gtk_text_buffer_get_line_count(b)) {
    line_start(b, last + 1, &e);
  } else {
    gtk_text_buffer_get_end_iter(b, &e);
    if (first > 0) line_end(b, first - 1, &s);  // take the preceding newline instead
  }
  gtk_text_buffer_begin_user_action(b);
  gtk_text_buffer_delete(b, &s, &e);
  gtk_text_buffer_end_user_action(b);
  scroll_to_cursor(v);
}

void move_lines(GtkTextView* v, bool up) {
  GtkTextBuffer* b = gtk_text_view_get_buffer(v);
  int first, last;
  selected_lines(b, &first, &last);
  if (up ? first == 0 : last + 1 >= gtk_text_buffer_get_line_count(b)) return;

  GtkTextIter ins, bound;
  gtk_text_buffer_get_iter_at_mark(b, &ins, gtk_text_buffer_get_insert(b));
  gtk_text_buffer_get_iter_at_mark(b, &bound, gtk_text_buffer_get_selection_bound(b));
  int ins_off = gtk_text_iter_get_offset(&ins), bound_off = gtk_text_iter_get_offset(&bound);

  GtkTextIter bs, be, os, oe;
  line_start(b, first, &bs);
  line_end(b, last, &be);
  int other = up ? first - 1 : last + 1;
  line_start(b, other, &os);
  line_end(b, other, &oe);
  std::string block = text_between(b, &bs, &be);
  std::string other_text = text_between(b, &os, &oe);
  int other_len = (int)g_utf8_strlen(other_text.c_str(), -1) + 1;
  int shift = up ? -other_len : other_len;

  gtk_text_buffer_begin_user_action(b);
  GtkTextIter from = up ? os : bs, to = up ? be : oe;
  gtk_text_buffer_delete(b, &from, &to);
  std::string joined = up ? block + "\n" + other_text : other_text + "\n" + block;
  gtk_text_buffer_insert(b, &from, joined.c_str(), -1);
  GtkTextIter a, c;
  gtk_text_buffer_get_iter_at_offset(b, &a, ins_off + shift);
  gtk_text_buffer_get_iter_at_offset(b, &c, bound_off + shift);
  gtk_text_buffer_select_range(b, &a, &c);
  gtk_text_buffer_end_user_action(b);
  scroll_to_cursor(v);
}

bool handle_key(GtkTextView* view, guint keyval, GdkModifierType state, const Options& o) {
  if (!gtk_text_view_get_editable(view)) return false;
  auto mods = state & (GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_ALT_MASK | GDK_SUPER_MASK);
  switch (keyval) {
    case GDK_KEY_Return:
    case GDK_KEY_KP_Enter:
      if (mods != 0 || !o.auto_indent) return false;
      newline(view, o);
      return true;
    case GDK_KEY_Tab:
    case GDK_KEY_KP_Tab:
      if (mods == 0) tab(view, o);
      else if (mods == GDK_SHIFT_MASK) indent_lines(view, o, false);
      else return false;
      return true;
    case GDK_KEY_ISO_Left_Tab:
      if (mods != 0 && mods != GDK_SHIFT_MASK) return false;
      indent_lines(view, o, false);
      return true;
    case GDK_KEY_d:
    case GDK_KEY_D:
      if (mods != GDK_CONTROL_MASK) return false;
      duplicate(view);
      return true;
    case GDK_KEY_k:
    case GDK_KEY_K:
      if (mods != (GDK_CONTROL_MASK | GDK_SHIFT_MASK)) return false;
      delete_lines(view);
      return true;
    case GDK_KEY_Up:
    case GDK_KEY_Down:
      if (mods != GDK_ALT_MASK) return false;
      move_lines(view, keyval == GDK_KEY_Up);
      return true;
    default:
      return false;
  }
}

}  // namespace text_ops
