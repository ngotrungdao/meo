int64_t mn_insert(void *ctx, const char *text) {
    Ui *u = ctx;
    if (u->phase != INPUT || u->insertion[0]) return STATE;
    if (!text_ok(text,1024)) return RANGE;
    for (const unsigned char *p=(const unsigned char *)text; *p; ++p)
        if ((*p < 32 && *p != '\n') || *p == 127) return RANGE;
    memcpy(u->insertion,text,strlen(text)+1);
    return 0;
}
int64_t mn_selection(void *ctx, void *bytes, int64_t capacity) {
    Ui *u = ctx;
    if (u->phase != INPUT) return STATE;
    if (u->focus != u->active) return 0;
    if (!bytes || capacity < u->selection_bytes) return SPACE;
    memcpy(bytes,u->selection,(size_t)u->selection_bytes);
    return u->selection_bytes;
}
static int byte_offset(const char *text, int length, int glyphs) {
    int offset = 0;
    while (offset < length && glyphs-- > 0) {
        nk_rune rune;
        offset += nk_utf_decode(text+offset,&rune,length-offset);
    }
    return offset;
}

enum { SINGLE_LINE, MULTI_LINE, READ_ONLY, READ_ONLY_MULTI, DISABLED_FIELD };
enum { FREE_TEXT, INTEGER_TEXT, DECIMAL_TEXT, HEX_TEXT, ASCII_TEXT, BINARY_TEXT, OCTAL_TEXT };

static void remember(EditVersion *v, const void *p, int n, int cursor) {
    memcpy(v->bytes,p,(size_t)n);
    v->length = n;
    v->cursor = cursor;
}

static int accepts_text(const char *s, int n, int multi, int filter) {
    for (int i=0; i<n; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n' && multi && filter == FREE_TEXT) continue;
        if (c < 32 || c == 127) return 0;
        if (filter == ASCII_TEXT && c < 127) continue;
        if (filter == BINARY_TEXT && (c < '0' || c > '1')) return 0;
        if (filter == OCTAL_TEXT && (c < '0' || c > '7')) return 0;
        if (filter == FREE_TEXT || (c >= '0' && c <= '9')) continue;
        if (filter == HEX_TEXT && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) continue;
        if ((filter == INTEGER_TEXT || filter == DECIMAL_TEXT) && c == '-') continue;
        if (filter == DECIMAL_TEXT && c == '.') continue;
        return 0;
    }
    return 1;
}

static struct MnField field(Ui *u, int64_t id, void *bytes, int64_t capacity,
                            int64_t length, int mode, int filter, int force) {
    if (!u->visible || !u->rows[u->depth]) return (struct MnField){.length=STATE};
    if (u->field_count >= 96) return (struct MnField){.length=SPACE};
    for (int i=0; i<u->field_count; ++i)
        if (u->fields[i] == id || u->fields[i] == -id) return (struct MnField){.length=STATE};
    int multi = mode == MULTI_LINE || mode == READ_ONLY_MULTI;
    int disabled = mode == DISABLED_FIELD || u->disabled;
    int eligible = !disabled && interactive(u);
    int writable = !disabled && (mode == SINGLE_LINE || mode == MULTI_LINE);
    if (!bytes || capacity < 1 || capacity > 1024 || length < 0 || length > capacity ||
        !valid_utf8(bytes,(int)length) || (multi && filter != FREE_TEXT) ||
        (id != INT64_MAX && !accepts_text(bytes,(int)length,multi,filter)))
        return (struct MnField){.length=RANGE};

    struct nk_context *nk = &u->nk;
    struct nk_window *win = nk->current;
    struct nk_keyboard *keys = &nk->input.keyboard;
    int focused = eligible && (force || u->focus == id);
    int continuing = focused && !force && u->active == id;
    int cancel = continuing && writable && u->action == ESCAPE_FIELD;
    int enter = nk_input_is_key_pressed(&nk->input,NK_KEY_ENTER);
    int newline = multi && enter && !u->action;
    int n = (int)length;
    if (cancel) {
        if (u->original_bytes > capacity) return (struct MnField){.length=SPACE};
        n = u->original_bytes;
        memcpy(u->edit,u->original,(size_t)n);
    } else memcpy(u->edit,bytes,(size_t)n);
    u->edit[n] = 0;

    /* Bind the caller's stable identity to this draw position. Nuklear's
       own edit sequence changes when a sibling disappears or is clipped. */
    struct nk_edit_state cursor = continuing ? u->cursor : (struct nk_edit_state){0};
    int end = nk_utf_len(u->edit,n);
    if (!continuing || cancel) cursor.cursor = cursor.sel_start = cursor.sel_end = end;
    cursor.cursor = NK_CLAMP(0,cursor.cursor,end);
    cursor.sel_start = NK_CLAMP(0,cursor.sel_start,end);
    cursor.sel_end = NK_CLAMP(0,cursor.sel_end,end);
    EditVersion *current = &u->history[u->current_version];
    int matches = continuing && current->length == n && !memcmp(current->bytes,u->edit,(size_t)n);
    int version = u->current_version;
    int history = matches && writable && !cancel && (u->keys[26].pressed || u->keys[27].pressed);
    if (history) {
        version = NK_CLAMP(0, version + (u->keys[26].pressed ? -1 : 1), u->last_version);
        EditVersion *v = &u->history[version];
        if (v->length > capacity) return (struct MnField){.length=SPACE};
        if (!accepts_text(v->bytes,v->length,multi,filter)) return (struct MnField){.length=RANGE};
        n = v->length;
        memcpy(u->edit,v->bytes,(size_t)n);
        u->edit[n] = 0;
        cursor.cursor = cursor.sel_start = cursor.sel_end = v->cursor;
    } else if (focused && writable && !cancel) {
        int paste = (int)strlen(u->insertion), typed = keys->text_len;
        if (!accepts_text(u->insertion,paste,multi,filter) ||
            !accepts_text(keys->text,typed,multi,filter)) return (struct MnField){.length=RANGE};
        int added = paste + typed + newline;
        if (added) {
            int a = cursor.sel_start, b = cursor.sel_end;
            if (a == b) a = b = cursor.cursor;
            int first = byte_offset(u->edit,n,NK_MIN(a,b));
            int last = byte_offset(u->edit,n,NK_MAX(a,b));
            if (n - (last-first) + added > capacity) return (struct MnField){.length=SPACE};
            memmove(u->edit+first+added,u->edit+last,(size_t)(n-last+1));
            memcpy(u->edit+first,u->insertion,(size_t)paste);
            memcpy(u->edit+first+paste,keys->text,(size_t)typed);
            if (newline) u->edit[first+added-1] = '\n';
            n += added - (last-first);
            cursor.cursor = cursor.sel_start = cursor.sel_end =
                NK_MIN(a,b) + nk_utf_len(u->edit+first,added);
        }
    }
    int status = reserve(u,n);
    if (status) return (struct MnField){.length=status};
    cursor.seq = win->edit.seq;
    win->edit = cursor;
    nk_flags flags = (multi ? NK_EDIT_BOX : NK_EDIT_FIELD) | NK_EDIT_SIG_ENTER;
    if (focused) nk_edit_focus(nk,flags);
    else nk_edit_unfocus(nk);

    /* Text was staged atomically. Leave navigation and mouse selection to
       Nuklear, including on read-only fields, and mask destructive keys. */
    struct nk_keyboard saved = *keys;
    keys->text_len = 0;
    if (!writable || cancel || history) {
        keys->keys[NK_KEY_DEL] = (struct nk_key){0};
        keys->keys[NK_KEY_BACKSPACE] = (struct nk_key){0};
    }
    if (disabled) disable(u);
    nk_flags result = nk_edit_string(nk,flags,u->edit,&n,sizeof u->edit,nk_filter_default);
    if (disabled) enable(u);
    *keys = saved;
    int active = eligible && !!(result & NK_EDIT_ACTIVE);
    u->fields[u->field_count++] = result && eligible ? id : -id;
    if (focused) {
        keys->text_len = 0;
        u->insertion[0] = 0;
    }
    if (!result) return (struct MnField){.length=length};
    if (n < 0 || n > capacity || !valid_utf8(u->edit,n)) return (struct MnField){.length=INVALID};
    int commit = active && writable && id != INT64_MAX &&
        (u->action == COMMIT_FIELD || (!multi && enter && !u->action));
    if (active && !commit && u->action != ESCAPE_FIELD) {
        if (!matches) {
            u->current_version = u->last_version = 0;
            remember(u->history,bytes,(int)length,nk_utf_len(bytes,(int)length));
        }
        if (history) u->current_version = version;
        else if (writable && (length != n || memcmp(bytes,u->edit,(size_t)n))) {
            if (u->current_version == 8) {
                memmove(u->history,u->history+1,8*sizeof(EditVersion));
                --u->current_version;
            }
            u->last_version = ++u->current_version;
        }
        remember(&u->history[u->current_version],u->edit,n,win->edit.cursor);
        if (!continuing) {
            memcpy(u->original,bytes,(size_t)length);
            u->original_bytes = (int)length;
        }
        u->focus = u->active = id;
        u->stop_focus = 0;
        u->cursor = win->edit;
        int a = win->edit.sel_start, b = win->edit.sel_end;
        int first = byte_offset(u->edit,n,NK_MIN(a,b));
        u->selection_bytes = byte_offset(u->edit,n,NK_MAX(a,b)) - first;
        memcpy(u->selection,u->edit+first,(size_t)u->selection_bytes);
    } else if (focused || active || u->active == id) {
        if (u->focus == id) u->focus = 0;
        u->active = 0;
        u->selection_bytes = u->original_bytes = 0;
        nk_edit_unfocus(nk);
        active = 0;
    }
    if (writable) memcpy(bytes,u->edit,(size_t)n);
    return (struct MnField){writable ? n : length,active,commit,cancel};
}

struct MnField mn_field(void *ctx, int64_t id, void *bytes, int64_t capacity,
                        int64_t length, int64_t mode, int64_t filter) {
    if (id < 1 || id > INT_MAX || mode < SINGLE_LINE || mode > DISABLED_FIELD ||
        filter < FREE_TEXT || filter > OCTAL_TEXT) return (struct MnField){.length=RANGE};
    return field(ctx,id,bytes,capacity,length,(int)mode,(int)filter,0);
}
int64_t mn_edit(void *ctx, void *bytes, int64_t capacity, int64_t length, int64_t focus) {
    return field(ctx,INT64_MAX,bytes,capacity,length,SINGLE_LINE,FREE_TEXT,!!focus).length;
}
