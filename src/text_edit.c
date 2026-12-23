#define _DEFAULT_SOURCE

#include "text_edit.h"
#include "render.h"

#include <X11/keysym.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_EDIT_DOUBLE_CLICK_MS 300
#define TEXT_EDIT_DOUBLE_CLICK_SLOP 6

static int utf8_prev_index(const char *s, int pos) {
    if (pos <= 0) {
        return 0;
    }
    pos--;
    while (pos > 0 && ((unsigned char)s[pos] & 0xC0U) == 0x80U) {
        pos--;
    }
    return pos;
}

static int utf8_next_index(const char *s, int pos) {
    int len = (int)strlen(s);
    if (pos >= len) {
        return len;
    }
    pos++;
    while (pos < len && ((unsigned char)s[pos] & 0xC0U) == 0x80U) {
        pos++;
    }
    return pos;
}

static uint32_t utf8_decode_at(const char *s, int pos, int len) {
    const unsigned char *p = (const unsigned char *)s + pos;
    if (pos >= len) {
        return 0;
    }
    if (p[0] < 0x80U) {
        return p[0];
    }
    if ((p[0] & 0xE0U) == 0xC0U && pos + 1 < len) {
        return ((uint32_t)(p[0] & 0x1FU) << 6) |
               (uint32_t)(p[1] & 0x3FU);
    }
    if ((p[0] & 0xF0U) == 0xE0U && pos + 2 < len) {
        return ((uint32_t)(p[0] & 0x0FU) << 12) |
               ((uint32_t)(p[1] & 0x3FU) << 6) |
               (uint32_t)(p[2] & 0x3FU);
    }
    if ((p[0] & 0xF8U) == 0xF0U && pos + 3 < len) {
        return ((uint32_t)(p[0] & 0x07U) << 18) |
               ((uint32_t)(p[1] & 0x3FU) << 12) |
               ((uint32_t)(p[2] & 0x3FU) << 6) |
               (uint32_t)(p[3] & 0x3FU);
    }
    return p[0];
}

static int utf8_cp_is_word(uint32_t cp) {
    if (cp < 0x80U) {
        return isalnum((int)cp) || cp == '_';
    }
    if (cp == 0x00A0U || cp == 0x2028U || cp == 0x2029U ||
        cp == 0x202FU || cp == 0x205FU || cp == 0x3000U) {
        return 0;
    }
    if (cp >= 0x2000U && cp <= 0x200AU) {
        return 0;
    }
    return 1;
}

static int utf8_prev_word(const char *s, int pos) {
    int len = (int)strlen(s);
    while (pos > 0) {
        int prev = utf8_prev_index(s, pos);
        if (utf8_cp_is_word(utf8_decode_at(s, prev, len))) {
            break;
        }
        pos = prev;
    }
    while (pos > 0) {
        int prev = utf8_prev_index(s, pos);
        if (!utf8_cp_is_word(utf8_decode_at(s, prev, len))) {
            break;
        }
        pos = prev;
    }
    return pos;
}

static int utf8_next_word(const char *s, int pos) {
    int len = (int)strlen(s);
    while (pos < len) {
        if (utf8_cp_is_word(utf8_decode_at(s, pos, len))) {
            break;
        }
        pos = utf8_next_index(s, pos);
    }
    while (pos < len) {
        if (!utf8_cp_is_word(utf8_decode_at(s, pos, len))) {
            break;
        }
        pos = utf8_next_index(s, pos);
    }
    while (pos < len) {
        if (utf8_cp_is_word(utf8_decode_at(s, pos, len))) {
            break;
        }
        pos = utf8_next_index(s, pos);
    }
    return pos;
}

static int edit_clamp_index(int idx, int len) {
    if (idx < 0) {
        return 0;
    }
    if (idx > len) {
        return len;
    }
    return idx;
}

static int text_edit_has_selection(const TextEdit *te) {
    if (!te || !te->text || te->sel < 0 || te->sel == te->cursor) {
        return 0;
    }
    int len = (int)strlen(te->text);
    int a = edit_clamp_index(te->sel, len);
    int b = edit_clamp_index(te->cursor, len);
    return a != b;
}

static void text_edit_selection_range(const TextEdit *te,
                                      int *start, int *end) {
    int len = (int)strlen(te->text);
    int a = edit_clamp_index(te->sel, len);
    int b = edit_clamp_index(te->cursor, len);
    if (a > b) {
        int tmp = a;
        a = b;
        b = tmp;
    }
    *start = a;
    *end = b;
}

static void text_edit_move_cursor(TextEdit *te, int new_cursor, int extend) {
    if (extend) {
        if (te->sel < 0) {
            te->sel = te->cursor;
        }
    } else {
        te->sel = -1;
    }
    te->cursor = new_cursor;
}

static void text_edit_push_undo(TextEdit *te) {
    if (!te || !te->text) {
        return;
    }
    if (te->undo_count >= TEXT_EDIT_UNDO_DEPTH) {
        memmove(&te->undo[0], &te->undo[1],
                (size_t)(TEXT_EDIT_UNDO_DEPTH - 1) * sizeof(te->undo[0]));
        te->undo_count = TEXT_EDIT_UNDO_DEPTH - 1;
    }
    TextEditUndoState *u = &te->undo[te->undo_count++];
    snprintf(u->text, sizeof(u->text), "%s", te->text);
    u->cursor = te->cursor;
    u->sel = te->sel;
}

static void text_edit_notify_changed(TextEdit *te) {
    if (te && te->on_changed) {
        te->on_changed(te->callback_data, te);
    }
}

static int text_edit_undo(TextEdit *te) {
    if (!te || !te->text || te->undo_count <= 0) {
        return 0;
    }
    TextEditUndoState *u = &te->undo[--te->undo_count];
    snprintf(te->text, te->cap, "%s", u->text);
    int len = (int)strlen(te->text);
    te->cursor = edit_clamp_index(u->cursor, len);
    te->sel = (u->sel >= 0) ? edit_clamp_index(u->sel, len) : -1;
    text_edit_notify_changed(te);
    return 1;
}

static void text_edit_delete_range(TextEdit *te, int start, int end) {
    if (!te || !te->text) {
        return;
    }
    int len = (int)strlen(te->text);
    start = edit_clamp_index(start, len);
    end = edit_clamp_index(end, len);
    if (end < start) {
        int tmp = start;
        start = end;
        end = tmp;
    }
    if (end == start) {
        te->cursor = start;
        te->sel = -1;
        return;
    }
    text_edit_push_undo(te);
    memmove(te->text + start, te->text + end,
            (size_t)(len - end) + 1);
    te->cursor = start;
    te->sel = -1;
    text_edit_notify_changed(te);
}

static int text_edit_insert_bytes(TextEdit *te,
                                  const char *data, int data_len) {
    if (!te || !te->text || data_len <= 0) {
        return 0;
    }
    char filtered[256];
    if (te->input_filter) {
        int filtered_len = te->input_filter(te->callback_data, te, data,
                                            data_len, filtered,
                                            (int)sizeof(filtered));
        if (filtered_len <= 0) {
            return 0;
        }
        if (filtered_len > (int)sizeof(filtered)) {
            filtered_len = (int)sizeof(filtered);
        }
        data = filtered;
        data_len = filtered_len;
    }
    int len = (int)strlen(te->text);
    int start = 0;
    int end = 0;
    int had_sel = text_edit_has_selection(te);
    if (had_sel) {
        text_edit_selection_range(te, &start, &end);
    } else {
        te->cursor = edit_clamp_index(te->cursor, len);
        start = te->cursor;
        end = start;
    }
    size_t new_len = (size_t)len - (size_t)(end - start) +
                     (size_t)data_len;
    if (new_len + 1 > te->cap) {
        return 0;
    }
    text_edit_push_undo(te);
    if (end > start) {
        memmove(te->text + start, te->text + end,
                (size_t)(len - end) + 1);
        len -= end - start;
    }
    memmove(te->text + start + data_len, te->text + start,
            (size_t)(len - start) + 1);
    memcpy(te->text + start, data, (size_t)data_len);
    te->cursor = start + data_len;
    te->sel = -1;
    text_edit_notify_changed(te);
    return 1;
}

static int text_edit_sanitize_paste(const char *text, int len,
                                    char *out, size_t out_cap) {
    size_t n = 0;
    int i = 0;
    while (i < len) {
        unsigned char c = (unsigned char)text[i];
        size_t clen = 1;
        if ((c & 0xF8U) == 0xF0U) {
            clen = 4;
        } else if ((c & 0xF0U) == 0xE0U) {
            clen = 3;
        } else if ((c & 0xE0U) == 0xC0U) {
            clen = 2;
        }
        if (i + (int)clen > len) {
            clen = 1;
        }
        if (c == 0) {
            i += (int)clen;
            continue;
        }
        if (c < 0x20U || c == 0x7FU) {
            if (n + 1 >= out_cap) {
                break;
            }
            out[n++] = ' ';
        } else {
            if (n + clen >= out_cap) {
                break;
            }
            memcpy(out + n, text + i, clen);
            n += clen;
        }
        i += (int)clen;
    }
    out[n] = '\0';
    return (int)n;
}

static int text_edit_paste(TextEdit *te, const char *text, int len) {
    if (!te || !te->text || !text || len <= 0) {
        return 0;
    }
    int cur_len = (int)strlen(te->text);
    int sel_start = 0;
    int sel_end = 0;
    int had_sel = text_edit_has_selection(te);
    if (had_sel) {
        text_edit_selection_range(te, &sel_start, &sel_end);
    }
    int remaining = cur_len - (had_sel ? (sel_end - sel_start) : 0);
    int available = (int)te->cap - 1 - remaining;
    if (available <= 0) {
        return 0;
    }
    char clean[TEXT_EDIT_UNDO_TEXT_CAP];
    if ((size_t)available + 1 > sizeof(clean)) {
        available = (int)sizeof(clean) - 1;
    }
    int clean_len = text_edit_sanitize_paste(text, len, clean,
                                             (size_t)available + 1);
    if (clean_len <= 0) {
        return 0;
    }
    return text_edit_insert_bytes(te, clean, clean_len);
}

static int text_edit_paste_callback(void *userdata, const char *text,
                                    int len) {
    TextEdit *te = (TextEdit *)userdata;
    if (!te || !te->text || te->paste_target != te->text) {
        if (te) {
            te->paste_target = NULL;
        }
        return 0;
    }
    te->paste_target = NULL;
    return text_edit_paste(te, text, len);
}

static int text_edit_index_from_x(Display *d, XftFont *font,
                                  const char *s, int x_rel, int scroll) {
    int len = (int)strlen(s);
    int target = x_rel + scroll;
    if (target <= 0) {
        return 0;
    }
    XGlyphInfo total;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)s, len, &total);
    if (target >= total.xOff) {
        return len;
    }
    int best = 0;
    int best_diff = target;
    int pos = 0;
    while (pos < len) {
        pos = utf8_next_index(s, pos);
        XGlyphInfo ext;
        XftTextExtentsUtf8(d, font, (const FcChar8 *)s, pos, &ext);
        int diff = ext.xOff - target;
        if (diff < 0) {
            diff = -diff;
        }
        if (diff < best_diff) {
            best_diff = diff;
            best = pos;
        }
    }
    return best;
}

static int key_is_letter(KeySym ks, KeySym latin_lower, KeySym latin_upper,
                         KeySym cyrillic_lower, KeySym cyrillic_upper) {
    return ks == latin_lower || ks == latin_upper ||
           ks == cyrillic_lower || ks == cyrillic_upper;
}

void text_edit_init(TextEdit *te, Clipboard *clipboard) {
    if (!te) {
        return;
    }
    memset(te, 0, sizeof(*te));
    te->clipboard = clipboard;
    te->sel = -1;
}

void text_edit_set_clipboard(TextEdit *te, Clipboard *clipboard) {
    if (te) {
        te->clipboard = clipboard;
    }
}

void text_edit_set_callbacks(TextEdit *te, TextEditInputFilter input_filter,
                             TextEditChangedFn on_changed, void *userdata) {
    if (!te) {
        return;
    }
    te->input_filter = input_filter;
    te->on_changed = on_changed;
    te->callback_data = userdata;
}

int text_edit_hex_input_filter(void *userdata, TextEdit *te,
                               const char *in, int in_len,
                               char *out, int out_cap) {
    (void)userdata;
    (void)te;
    int n = 0;
    for (int i = 0; i < in_len && n < out_cap; i++) {
        unsigned char ch = (unsigned char)in[i];
        if (isxdigit(ch)) {
            out[n++] = (char)tolower(ch);
        }
    }
    return n;
}

void text_edit_hex_changed(void *userdata, TextEdit *te) {
    TextEditHexColor *hex = (TextEditHexColor *)userdata;
    if (!hex || !te || !te->text) {
        return;
    }
    hex->edited = 1;
    char *buf = te->text;
    int len = (int)strlen(buf);
    for (int i = 0; i < len; i++) {
        if (isxdigit((unsigned char)buf[i])) {
            buf[i] = (char)tolower((unsigned char)buf[i]);
        }
    }
    if (len == 0) {
        if (te->cap > 1) {
            buf[0] = '#';
            buf[1] = '\0';
            te->cursor = 1;
            te->sel = -1;
            len = 1;
        }
    } else if (buf[0] != '#') {
        if (len >= (int)te->cap - 1) {
            len--;
            buf[len] = '\0';
            if (te->cursor > len) {
                te->cursor = len;
            }
            if (te->sel > len) {
                te->sel = len;
            }
        }
        memmove(buf + 1, buf, (size_t)len + 1);
        buf[0] = '#';
        if (te->cursor > 0) {
            te->cursor++;
        } else {
            te->cursor = 1;
        }
        if (te->sel >= 0) {
            te->sel++;
        }
        len++;
    }
    if (len == 7 && buf[0] == '#' && hex->target) {
        int valid = 1;
        for (int i = 1; i < 7; i++) {
            if (!isxdigit((unsigned char)buf[i])) {
                valid = 0;
                break;
            }
        }
        if (valid && strcmp(hex->target, buf) != 0) {
            strcpy(hex->target, buf);
            hex->changed = 1;
        }
    }
}

void text_edit_bind(TextEdit *te, char *text, size_t cap) {
    if (!te) {
        return;
    }
    if (te->text == text && te->cap == cap) {
        return;
    }
    te->text = text;
    te->cap = cap;
    te->cursor = 0;
    te->sel = -1;
    te->scroll = 0;
    te->dragging = 0;
    te->last_click_time = 0;
    te->last_click_x = 0;
    te->last_click_y = 0;
    te->paste_target = NULL;
    te->undo_count = 0;
}

void text_edit_unbind(TextEdit *te) {
    if (!te) {
        return;
    }
    te->text = NULL;
    te->cap = 0;
    te->cursor = 0;
    te->sel = -1;
    te->scroll = 0;
    te->dragging = 0;
    te->last_click_time = 0;
    te->last_click_x = 0;
    te->last_click_y = 0;
    te->paste_target = NULL;
    te->undo_count = 0;
}

int text_edit_handle_key(TextEdit *te, KeySym ks,
                         const char *chars, int chars_len,
                         unsigned int state) {
    if (!te || !te->text) {
        return TEXT_EDIT_KEY_NOT_HANDLED;
    }
    char *tbuf = te->text;
    int len = (int)strlen(tbuf);
    int shift = (state & ShiftMask) != 0;
    int ctrl = (state & ControlMask) != 0;
    int alt = (state & Mod1Mask) != 0;
    int word_mod = ctrl || alt;
    int cursor = edit_clamp_index(te->cursor, len);

    te->cursor = cursor;
    if (te->sel >= 0) {
        te->sel = edit_clamp_index(te->sel, len);
    }

    if (ks == XK_Return || ks == XK_KP_Enter || ks == XK_Tab) {
        te->dragging = 0;
        return TEXT_EDIT_KEY_HANDLED | TEXT_EDIT_KEY_LEAVE_FIELD;
    }
    if (ctrl && key_is_letter(ks, XK_a, XK_A,
                              XK_Cyrillic_ef, XK_Cyrillic_EF)) {
        te->sel = 0;
        te->cursor = len;
        te->dragging = 0;
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ctrl && key_is_letter(ks, XK_u, XK_U,
                              XK_Cyrillic_ghe, XK_Cyrillic_GHE)) {
        text_edit_delete_range(te, 0, len);
        return TEXT_EDIT_KEY_HANDLED | TEXT_EDIT_KEY_CHANGED;
    }
    if (ctrl && key_is_letter(ks, XK_c, XK_C,
                              XK_Cyrillic_es, XK_Cyrillic_ES)) {
        if (text_edit_has_selection(te) && te->clipboard) {
            int start = 0;
            int end = 0;
            text_edit_selection_range(te, &start, &end);
            clipboard_copy(te->clipboard, tbuf + start,
                           (size_t)(end - start));
        }
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ctrl && key_is_letter(ks, XK_x, XK_X,
                              XK_Cyrillic_che, XK_Cyrillic_CHE)) {
        int changed = 0;
        if (text_edit_has_selection(te) && te->clipboard) {
            int start = 0;
            int end = 0;
            text_edit_selection_range(te, &start, &end);
            if (clipboard_copy(te->clipboard, tbuf + start,
                               (size_t)(end - start))) {
                text_edit_delete_range(te, start, end);
                changed = 1;
            }
        }
        return TEXT_EDIT_KEY_HANDLED |
               (changed ? TEXT_EDIT_KEY_CHANGED : 0);
    }
    if (ctrl && key_is_letter(ks, XK_v, XK_V,
                              XK_Cyrillic_em, XK_Cyrillic_EM)) {
        if (te->clipboard &&
            clipboard_request_paste(te->clipboard,
                                    text_edit_paste_callback, te)) {
            te->paste_target = te->text;
        } else {
            te->paste_target = NULL;
        }
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ctrl && key_is_letter(ks, XK_z, XK_Z,
                              XK_Cyrillic_ya, XK_Cyrillic_YA)) {
        int changed = text_edit_undo(te);
        return TEXT_EDIT_KEY_HANDLED |
               (changed ? TEXT_EDIT_KEY_CHANGED : 0);
    }
    if (ks == XK_Home || ks == XK_KP_Home) {
        text_edit_move_cursor(te, 0, shift);
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ks == XK_End || ks == XK_KP_End) {
        text_edit_move_cursor(te, len, shift);
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ks == XK_Left || ks == XK_KP_Left) {
        int nc = word_mod ? utf8_prev_word(tbuf, cursor)
                          : utf8_prev_index(tbuf, cursor);
        text_edit_move_cursor(te, nc, shift);
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ks == XK_Right || ks == XK_KP_Right) {
        int nc = word_mod ? utf8_next_word(tbuf, cursor)
                          : utf8_next_index(tbuf, cursor);
        text_edit_move_cursor(te, nc, shift);
        return TEXT_EDIT_KEY_HANDLED;
    }
    if (ks == XK_BackSpace) {
        int changed = 0;
        if (text_edit_has_selection(te)) {
            int start = 0;
            int end = 0;
            text_edit_selection_range(te, &start, &end);
            text_edit_delete_range(te, start, end);
            changed = 1;
        } else if (cursor > 0) {
            int start = word_mod ? utf8_prev_word(tbuf, cursor)
                                 : utf8_prev_index(tbuf, cursor);
            text_edit_delete_range(te, start, cursor);
            changed = 1;
        }
        return TEXT_EDIT_KEY_HANDLED |
               (changed ? TEXT_EDIT_KEY_CHANGED : 0);
    }
    if (ks == XK_Delete || ks == XK_KP_Delete) {
        int changed = 0;
        if (text_edit_has_selection(te)) {
            int start = 0;
            int end = 0;
            text_edit_selection_range(te, &start, &end);
            text_edit_delete_range(te, start, end);
            changed = 1;
        } else if (cursor < len) {
            int end = word_mod ? utf8_next_word(tbuf, cursor)
                               : utf8_next_index(tbuf, cursor);
            text_edit_delete_range(te, cursor, end);
            changed = 1;
        }
        return TEXT_EDIT_KEY_HANDLED |
               (changed ? TEXT_EDIT_KEY_CHANGED : 0);
    }
    if (chars_len > 0 && !(state & ControlMask)) {
        int valid = 1;
        for (int i = 0; i < chars_len; i++) {
            if ((unsigned char)chars[i] < 32U || chars[i] == 127) {
                valid = 0;
                break;
            }
        }
        if (valid && text_edit_insert_bytes(te, chars, chars_len)) {
            return TEXT_EDIT_KEY_HANDLED | TEXT_EDIT_KEY_CHANGED;
        }
    }
    return TEXT_EDIT_KEY_NOT_HANDLED;
}

void text_edit_handle_press(TextEdit *te, Display *d, XftFont *font,
                            int x_rel, int y, unsigned int state, Time time) {
    if (!te || !te->text || !font) {
        return;
    }
    int len = (int)strlen(te->text);
    int pos = text_edit_index_from_x(d, font, te->text, x_rel, te->scroll);
    int double_click =
        te->last_click_time != 0 &&
        time - te->last_click_time <= TEXT_EDIT_DOUBLE_CLICK_MS &&
        abs(x_rel - te->last_click_x) <= TEXT_EDIT_DOUBLE_CLICK_SLOP &&
        abs(y - te->last_click_y) <= TEXT_EDIT_DOUBLE_CLICK_SLOP;

    te->last_click_time = time;
    te->last_click_x = x_rel;
    te->last_click_y = y;

    if (double_click) {
        te->sel = 0;
        te->cursor = len;
        te->dragging = 0;
    } else if (state & ShiftMask) {
        if (te->sel < 0) {
            te->sel = te->cursor;
        }
        te->cursor = pos;
        te->dragging = 0;
    } else {
        te->cursor = pos;
        te->sel = pos;
        te->dragging = 1;
    }
}

int text_edit_handle_motion(TextEdit *te, Display *d, XftFont *font,
                            int x_rel, unsigned int state) {
    if (!te || !te->text || !font || !te->dragging ||
        !(state & Button1Mask)) {
        return 0;
    }
    int pos = text_edit_index_from_x(d, font, te->text, x_rel, te->scroll);
    if (pos == te->cursor) {
        return 0;
    }
    te->cursor = pos;
    return 1;
}

void text_edit_handle_release(TextEdit *te) {
    if (!te || !te->dragging) {
        return;
    }
    if (te->sel == te->cursor) {
        te->sel = -1;
    }
    te->dragging = 0;
}

void text_edit_update_scroll(TextEdit *te, Display *d, XftFont *font,
                             int max_w) {
    if (!te || !te->text || !font || max_w <= 0) {
        return;
    }
    XGlyphInfo cur;
    XGlyphInfo total;
    int len = (int)strlen(te->text);
    int cursor = edit_clamp_index(te->cursor, len);
    XftTextExtentsUtf8(d, font, (const FcChar8 *)te->text, cursor, &cur);
    XftTextExtentsUtf8(d, font, (const FcChar8 *)te->text, len, &total);
    if (cur.xOff - te->scroll > max_w - 4) {
        te->scroll = cur.xOff - max_w + 4;
    }
    if (cur.xOff - te->scroll < 0) {
        te->scroll = cur.xOff;
    }
    if (te->scroll < 0) {
        te->scroll = 0;
    }
    int max_scroll = (total.xOff > max_w) ? (total.xOff - max_w + 4) : 0;
    if (te->scroll > max_scroll) {
        te->scroll = max_scroll;
    }
}

void text_edit_draw_selection(TextEdit *te, Display *d, XftFont *font,
                              uint32_t *canvas, int canvas_w, int canvas_h,
                              int tx, int ry, int rw, int rh, uint32_t color) {
    if (!te || !te->text || !font || !text_edit_has_selection(te)) {
        return;
    }
    int start = 0;
    int end = 0;
    text_edit_selection_range(te, &start, &end);
    XGlyphInfo ext_start;
    XGlyphInfo ext_end;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)te->text, start, &ext_start);
    XftTextExtentsUtf8(d, font, (const FcChar8 *)te->text, end, &ext_end);
    int left = tx + ext_start.xOff - te->scroll;
    int right = tx + ext_end.xOff - te->scroll;
    int clip_l = tx;
    int clip_r = tx + rw;
    if (left < clip_l) {
        left = clip_l;
    }
    if (right > clip_r) {
        right = clip_r;
    }
    if (right > left) {
        canvas_draw_rounded_rect(canvas, canvas_w, canvas_h,
                                 left, ry + 4, right - left, rh - 8,
                                 3.0f, color, 1.0f, 0, 0);
    }
}

void text_edit_draw(TextEdit *te, Display *d, XftDraw *draw, XftColor *col,
                    XftFont *font, int tx, int ry, int rw, int rh) {
    if (!te || !te->text || !draw || !col || !font) {
        return;
    }
    int len = (int)strlen(te->text);
    int cursor = edit_clamp_index(te->cursor, len);
    int ty = ry + (rh + font->ascent - font->descent) / 2;
    XRectangle clip;
    clip.x = (short)tx;
    clip.y = (short)ry;
    clip.width = (unsigned short)rw;
    clip.height = (unsigned short)rh;
    XftDrawSetClipRectangles(draw, 0, 0, &clip, 1);
    XftDrawStringUtf8(draw, col, font, tx - te->scroll, ty,
                      (const FcChar8 *)te->text, len);
    XGlyphInfo cur;
    XftTextExtentsUtf8(d, font, (const FcChar8 *)te->text, cursor, &cur);
    int cx = tx + cur.xOff - te->scroll;
    int ch = font->ascent + font->descent;
    int cy = ry + (rh - ch) / 2;
    if (cx >= tx && cx < tx + rw) {
        XftDrawRect(draw, col, cx, cy, 2, (unsigned int)ch);
    }
    XftDrawSetClip(draw, None);
}
