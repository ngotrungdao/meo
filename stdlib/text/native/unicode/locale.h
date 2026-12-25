#ifndef MEO_TEXT_LOCALE_H
#define MEO_TEXT_LOCALE_H

enum { MEO_DEFAULT, MEO_TURKIC, MEO_LITHUANIAN };
enum { MEO_LOWER, MEO_UPPER, MEO_TITLE };

static int meo_locale(MeoTextSpan tag) {
    if (tag.length < 2 || (tag.length > 2 && tag.bytes[2] != '-')) return MEO_DEFAULT;
    int a = tag.bytes[0] | 32, b = tag.bytes[1] | 32;
    if ((a == 't' && b == 'r') || (a == 'a' && b == 'z')) return MEO_TURKIC;
    return a == 'l' && b == 't' ? MEO_LITHUANIAN : MEO_DEFAULT;
}

typedef struct { int cased; uint32_t base; } MeoCaseContext;

static uint32_t meo_next_above(MeoTextSpan t, size_t i) {
    while (i < t.length) {
        uint32_t cp;
        i += meo_text_decode(t.bytes + i, &cp);
        unsigned cc = meo_ccc(cp);
        if (!cc) break;
        if (cc == 230) return cp;
    }
    return 0;
}

static int meo_local_emit(const struct meo_string_sink *r, MeoTextSpan t, size_t i, uint32_t cp, int mode,
                          int locale, MeoCaseContext *state) {
    MeoCaseContext before = *state;
    if (!meo_case_is_ignorable(cp)) state->cased = meo_case_is_cased(cp);
    unsigned cc = meo_ccc(cp);
    if (!cc || cc == 230) state->base = cp;
    if (locale == MEO_TURKIC) {
        if (mode == MEO_LOWER) {
            if (cp == 0x307 && before.base == 'I') return 1;
            if (cp == 0x130) cp = 'i';
            if (cp == 'I' && meo_next_above(t, i) != 0x307) cp = 0x131;
        } else if (cp == 'i') cp = 0x130;
    } else if (locale == MEO_LITHUANIAN) {
        if (mode != MEO_LOWER && cp == 0x307 && MEO_PROP(meo_soft_dotted, before.base)) return 1;
        if (mode == MEO_LOWER) {
            if (cp == 0xcc || cp == 0xcd || cp == 0x128) {
                if (!meo_text_append_scalar(r, 'i')) return 0;
                if (!meo_text_append_scalar(r, 0x307)) return 0;
                return meo_text_append_scalar(r, cp == 0xcc ? 0x300 : cp == 0xcd ? 0x301 : 0x303);
            }
            if ((cp == 'I' || cp == 'J' || cp == 0x12e) && meo_next_above(t, i)) {
                if (!meo_text_append_scalar(r, cp == 'I' ? 'i' : cp == 'J' ? 'j' : 0x12f)) return 0;
                return meo_text_append_scalar(r, 0x307);
            }
        }
    }
    if (mode == MEO_LOWER) return meo_case_emit(r, t, i, cp, meo_case_lower, MEO_LEN(meo_case_lower), before.cased);
    else if (mode == MEO_UPPER) return meo_case_emit(r, t, i, cp, meo_case_upper, MEO_LEN(meo_case_upper), 0);
    else return meo_case_emit(r, t, i, cp, meo_case_title, MEO_LEN(meo_case_title), 0);
}

static void meo_local_case(const struct meo_string_sink *r, MeoTextSpan t, MeoTextSpan tag, int mode) {
    int locale = meo_locale(tag);
    MeoCaseContext state = {0};
    for (size_t i = 0; i < t.length;) {
        uint32_t cp;
        i += meo_text_decode(t.bytes + i, &cp);
        if (!meo_local_emit(r, t, i, cp, mode, locale, &state)) return;
    }
}

static void meo_text_lower_locale(const struct meo_string_sink *r, MeoTextSpan t, MeoTextSpan tag) {
    meo_local_case(r, t, tag, MEO_LOWER);
}
static void meo_text_upper_locale(const struct meo_string_sink *r, MeoTextSpan t, MeoTextSpan tag) {
    meo_local_case(r, t, tag, MEO_UPPER);
}

#endif
