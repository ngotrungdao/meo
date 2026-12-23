#ifndef VO4_TEXT_LOCALE_H
#define VO4_TEXT_LOCALE_H

enum { VO_DEFAULT, VO_TURKIC, VO_LITHUANIAN };
enum { VO_LOWER, VO_UPPER, VO_TITLE };

static int vo_locale(VoTextSpan tag) {
    if (tag.length < 2 || (tag.length > 2 && tag.bytes[2] != '-')) return VO_DEFAULT;
    int a = tag.bytes[0] | 32, b = tag.bytes[1] | 32;
    if ((a == 't' && b == 'r') || (a == 'a' && b == 'z')) return VO_TURKIC;
    return a == 'l' && b == 't' ? VO_LITHUANIAN : VO_DEFAULT;
}

typedef struct { int cased; uint32_t base; } VoCaseContext;

static uint32_t vo_next_above(VoTextSpan t, size_t i) {
    while (i < t.length) {
        uint32_t cp;
        i += vo_text_decode(t.bytes + i, &cp);
        unsigned cc = vo_ccc(cp);
        if (!cc) break;
        if (cc == 230) return cp;
    }
    return 0;
}

static int vo_local_emit(const struct vo4_string_sink *r, VoTextSpan t, size_t i, uint32_t cp, int mode,
                          int locale, VoCaseContext *state) {
    VoCaseContext before = *state;
    if (!vo_case_is_ignorable(cp)) state->cased = vo_case_is_cased(cp);
    unsigned cc = vo_ccc(cp);
    if (!cc || cc == 230) state->base = cp;
    if (locale == VO_TURKIC) {
        if (mode == VO_LOWER) {
            if (cp == 0x307 && before.base == 'I') return 1;
            if (cp == 0x130) cp = 'i';
            if (cp == 'I' && vo_next_above(t, i) != 0x307) cp = 0x131;
        } else if (cp == 'i') cp = 0x130;
    } else if (locale == VO_LITHUANIAN) {
        if (mode != VO_LOWER && cp == 0x307 && VO_PROP(vo_soft_dotted, before.base)) return 1;
        if (mode == VO_LOWER) {
            if (cp == 0xcc || cp == 0xcd || cp == 0x128) {
                if (!vo_text_append_scalar(r, 'i')) return 0;
                if (!vo_text_append_scalar(r, 0x307)) return 0;
                return vo_text_append_scalar(r, cp == 0xcc ? 0x300 : cp == 0xcd ? 0x301 : 0x303);
            }
            if ((cp == 'I' || cp == 'J' || cp == 0x12e) && vo_next_above(t, i)) {
                if (!vo_text_append_scalar(r, cp == 'I' ? 'i' : cp == 'J' ? 'j' : 0x12f)) return 0;
                return vo_text_append_scalar(r, 0x307);
            }
        }
    }
    if (mode == VO_LOWER) return vo_case_emit(r, t, i, cp, vo_case_lower, VO_LEN(vo_case_lower), before.cased);
    else if (mode == VO_UPPER) return vo_case_emit(r, t, i, cp, vo_case_upper, VO_LEN(vo_case_upper), 0);
    else return vo_case_emit(r, t, i, cp, vo_case_title, VO_LEN(vo_case_title), 0);
}

static void vo_local_case(const struct vo4_string_sink *r, VoTextSpan t, VoTextSpan tag, int mode) {
    int locale = vo_locale(tag);
    VoCaseContext state = {0};
    for (size_t i = 0; i < t.length;) {
        uint32_t cp;
        i += vo_text_decode(t.bytes + i, &cp);
        if (!vo_local_emit(r, t, i, cp, mode, locale, &state)) return;
    }
}

static void vo_text_lower_locale(const struct vo4_string_sink *r, VoTextSpan t, VoTextSpan tag) {
    vo_local_case(r, t, tag, VO_LOWER);
}
static void vo_text_upper_locale(const struct vo4_string_sink *r, VoTextSpan t, VoTextSpan tag) {
    vo_local_case(r, t, tag, VO_UPPER);
}

#endif
