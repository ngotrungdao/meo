/* Properties use the pinned editor's ASCII buffer. Bound its numeric
   prefix before Nuklear can parse it into a signed int. */
static struct MnNumber property(Ui *u, const char *label, double low, double value,
                                double high, double step, int integral, int enabled) {
    if (!u->visible || !u->rows[u->depth]) return (struct MnNumber){STATE,0};
    if (!text_ok(label,64) || !*label || *label == '#' ||
        !(low >= -1000000 && low <= value && value <= high && high <= 1000000 &&
          step >= 0.01 && step <= high-low)) return (struct MnNumber){RANGE,0};

    struct nk_context *nk = &u->nk;
    struct nk_property_state *p = &nk->current->property;
    nk_hash hash = nk_murmur_hash(label,(int)strlen(label),42);
    int hot = p->active && p->name == hash;
    struct nk_keyboard *keys = &nk->input.keyboard;
    enabled = enabled && !u->disabled;
    int edit = enabled && hot && p->state == NK_PROPERTY_EDIT &&
               u->action != ESCAPE_FIELD && !u->focus;
    int paste = 0;
    int limit = integral ? 9 : 24;
    if (p->prev_state == NK_PROPERTY_EDIT && p->prev_name == hash && p->prev_length > limit)
        return (struct MnNumber){RANGE,0};
    if (edit) {
        paste = (int)strlen(u->insertion);
        int filter = integral ? INTEGER_TEXT : DECIMAL_TEXT;
        if (!accepts_text(u->insertion,paste,0,filter) ||
            !accepts_text(keys->text,keys->text_len,0,filter)) return (struct MnNumber){RANGE,0};
        int extra = paste + keys->text_len;
        if (extra >= NK_INPUT_MAX || p->length + extra > limit)
            return (struct MnNumber){SPACE,0};
    }
    int status = reserve(u,(int)strlen(label) + NK_MAX_NUMBER_BUFFER);
    if (status) return (struct MnNumber){status,0};
    if (hot && (!enabled || u->action == ESCAPE_FIELD || u->focus)) {
        memset(p,0,sizeof *p);
        paste = 0;
    }
    /* A click can activate a property inside nk_do_edit. Don't let it
       consume text that was never checked against this property's limit. */
    int saved_length = keys->text_len;
    if (!edit) keys->text_len = 0;
    if (paste) {
        memcpy(keys->text+keys->text_len,u->insertion,(size_t)paste);
        keys->text_len += paste;
        u->insertion[0] = 0;
    }
    if (!enabled) disable(u);
    double result;
    if (integral) {
        int v = (int)value;
        nk_property_int(nk,label,(int)low,&v,(int)high,(int)step,1.0f);
        result = v;
    } else {
        result = value;
        nk_property_double(nk,label,low,&result,high,step,(float)step);
    }
    /* nk_do_property can leave a pointer to its stack number buffer. */
    memset(&nk->text_edit,0,sizeof nk->text_edit);
    if (!edit) keys->text_len = saved_length;
    if (!enabled) enable(u);
    if (!(result >= low && result <= high)) return (struct MnNumber){INVALID,0};
    return (struct MnNumber){0,enabled ? result : value};
}

struct MnNumber mn_property_int(void *ctx, const char *label, int64_t low, int64_t value,
                                int64_t high, int64_t step, int64_t enabled) {
    return property(ctx,label,(double)low,(double)value,(double)high,(double)step,1,!!enabled);
}
struct MnNumber mn_property_float(void *ctx, const char *label, double low, double value,
                                  double high, double step, int64_t enabled) {
    return property(ctx,label,low,value,high,step,0,!!enabled);
}

/* Send only exact tick indices through Nuklear's float slider. Keep the
   application's original double unchanged unless the user moves the thumb. */
static struct MnNumber ticks_control(Ui *u, double low, double value, double high, double step,
                                     int enabled, int heading, int gap) {
    if (!(low >= -1000000 && low <= value && value <= high && high <= 1000000 &&
          step >= 0.000001 && step <= high-low)) return (struct MnNumber){RANGE,0};
    double steps = (high-low)/step, pos = (value-low)/step;
    if (steps > 1000000.00000001) return (struct MnNumber){RANGE,0};
    int ticks = (int)(steps+0.5), index = (int)(pos+0.5);
    if (steps-ticks > 1e-8 || ticks-steps > 1e-8 || pos-index > 1e-8 || index-pos > 1e-8)
        return (struct MnNumber){RANGE,0};
    int status = reserve(u,0);
    if (status) return (struct MnNumber){status,0};
    if (!enabled) disable(u);
    int next = index;
    if (heading < 0) nk_slider_int(&u->nk,0,&next,ticks,1);
    else nk_knob_int(&u->nk,0,&next,ticks,1,(enum nk_heading)heading,(float)gap);
    if (!enabled) enable(u);
    if (next < 0 || next > ticks) return (struct MnNumber){INVALID,0};
    if (enabled && next != index)
        value = next == ticks ? high : low + next*step;
    return (struct MnNumber){0,value};
}
struct MnNumber mn_slider_int(void *ctx, int64_t low, int64_t value, int64_t high,
                              int64_t step, int64_t enabled) {
    return ticks_control(ctx,(double)low,(double)value,(double)high,(double)step,!!enabled,-1,0);
}
struct MnNumber mn_slider_float(void *ctx, double low, double value, double high,
                                double step, int64_t enabled) {
    return ticks_control(ctx,low,value,high,step,!!enabled,-1,0);
}

int64_t mn_color(void *ctx, int64_t rgba, int64_t enabled) {
    Ui *u = ctx;
    if (!u->visible || !u->rows[u->depth]) return STATE;
    if (rgba < 0 || rgba > UINT32_MAX) return RANGE;
    struct nk_rect r = nk_widget_bounds(&u->nk);
    if (r.w < 2*u->nk.style.font->height + 2 || r.h < 2) return RANGE;
    WIDGET(u,0);
    struct nk_colorf color = {(rgba >> 24)/255.0f, ((rgba >> 16)&255)/255.0f,
                              ((rgba >> 8)&255)/255.0f, (rgba&255)/255.0f};
    if (!enabled) disable(u);
    int changed = nk_color_pick(&u->nk,&color,NK_RGBA);
    if (!enabled) enable(u);
    if (!changed || !enabled) return rgba;
    float channels[] = {color.r,color.g,color.b,color.a};
    int64_t result = 0;
    for (int i=0;i<4;++i) {
        if (!(channels[i] >= 0 && channels[i] <= 1)) return INVALID;
        result = result*256 + (int)(channels[i]*255.0f+0.5f);
    }
    return result;
}
