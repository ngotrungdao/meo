#ifndef MEO_TEXT_WORDS_H
#define MEO_TEXT_WORDS_H

/* UAX #29 default word boundaries. WB3 rules use adjacent scalars.
   Subsequent rules skip Format, Extend and ZWJ except at segment start. */
typedef struct { unsigned previous, last, raw, odd_ri, started; } MeoWordState;

static int meo_wb_ignore(unsigned p) { return p == WB_Extend || p == WB_Format || p == WB_ZWJ; }
static int meo_wb_line(unsigned p) { return p == WB_CR || p == WB_LF || p == WB_Newline; }
static int meo_wb_letter(unsigned p) { return p == WB_ALetter || p == WB_Hebrew_Letter; }
static int meo_wb_mid(unsigned p) { return p == WB_MidNumLet || p == WB_Single_Quote; }
static int meo_wb_extend(unsigned p) { return meo_wb_letter(p) || p == WB_Numeric || p == WB_Katakana; }

static unsigned meo_wb_next(MeoTextSpan t, size_t i) {
    while (i < t.length) {
        uint32_t cp;
        i += meo_text_decode(t.bytes + i, &cp);
        unsigned p = MEO_PROP(meo_word_property, cp);
        if (!meo_wb_ignore(p)) return p;
    }
    return WB_Other;
}

static int meo_word_break(MeoWordState *s, MeoTextSpan t, size_t i, uint32_t cp) {
    unsigned a = s->previous, b = s->last, c = MEO_PROP(meo_word_property, cp), raw = s->raw;
    int first = !s->started, odd = s->odd_ri;
    s->started = 1;
    s->raw = c;
    if (!first && !meo_wb_line(raw) && meo_wb_ignore(c)) return 0;
    s->previous = b;
    s->last = c;
    s->odd_ri = c == WB_Regional_Indicator && !odd;
    if (first) return 1;
    if (raw == WB_CR && c == WB_LF) return 0;
    if (meo_wb_line(raw) || meo_wb_line(c)) return 1;
    if (raw == WB_ZWJ && MEO_PROP(meo_extended_pictographic, cp)) return 0;
    if (raw == WB_WSegSpace && c == WB_WSegSpace) return 0;
    if (meo_wb_letter(b) && meo_wb_letter(c)) return 0;
    if (meo_wb_letter(b) && (c == WB_MidLetter || meo_wb_mid(c)) && meo_wb_letter(meo_wb_next(t, i))) return 0;
    if (meo_wb_letter(a) && (b == WB_MidLetter || meo_wb_mid(b)) && meo_wb_letter(c)) return 0;
    if (b == WB_Hebrew_Letter && c == WB_Single_Quote) return 0;
    if (b == WB_Hebrew_Letter && c == WB_Double_Quote && meo_wb_next(t, i) == WB_Hebrew_Letter) return 0;
    if (a == WB_Hebrew_Letter && b == WB_Double_Quote && c == WB_Hebrew_Letter) return 0;
    if (b == WB_Numeric && (c == WB_Numeric || meo_wb_letter(c))) return 0;
    if (meo_wb_letter(b) && c == WB_Numeric) return 0;
    if (a == WB_Numeric && (b == WB_MidNum || meo_wb_mid(b)) && c == WB_Numeric) return 0;
    if (b == WB_Numeric && (c == WB_MidNum || meo_wb_mid(c)) && meo_wb_next(t, i) == WB_Numeric) return 0;
    if (b == WB_Katakana && c == WB_Katakana) return 0;
    if ((meo_wb_extend(b) || b == WB_ExtendNumLet) && c == WB_ExtendNumLet) return 0;
    if (b == WB_ExtendNumLet && meo_wb_extend(c)) return 0;
    return !(odd && c == WB_Regional_Indicator);
}

static void meo_text_title_words_locale(const struct meo_string_sink *r, MeoTextSpan t, MeoTextSpan tag) {
    MeoWordState word = {0};
    MeoCaseContext state = {0};
    int locale = meo_locale(tag), seen = 0;
    for (size_t i = 0; i < t.length;) {
        uint32_t cp;
        i += meo_text_decode(t.bytes + i, &cp);
        if (meo_word_break(&word, t, i, cp)) seen = 0;
        if (!seen && !meo_case_is_cased(cp)) {
            if (!meo_text_append_scalar(r, cp)) return;
            if (!meo_case_is_ignorable(cp)) state.cased = 0;
            continue;
        }
        if (!meo_local_emit(r, t, i, cp, seen ? MEO_LOWER : MEO_TITLE, locale, &state)) return;
        seen = 1;
    }
}
static void meo_text_title_words(const struct meo_string_sink *r, MeoTextSpan t) {
    meo_text_title_words_locale(r, t, (MeoTextSpan){0});
}

#endif
