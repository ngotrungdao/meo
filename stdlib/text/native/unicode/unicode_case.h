#ifndef MEO_TEXT_CASE_H
#define MEO_TEXT_CASE_H

/* Input spans are borrowed for this call. Only conversion writes to the
   caller's tracked result. Fold comparison uses two bounded cursors. */
#define MEO_CASE_COUNT(values) (sizeof(values) / sizeof(*(values)))

static unsigned meo_case_map(const MeoCaseMapping *table, size_t count, uint32_t cp, uint32_t *mapped) {
    size_t first = 0;
    while (first < count) {
        size_t middle = first + (count - first) / 2;
        const MeoCaseMapping *entry = &table[middle];
        if (cp < entry->first)
            count = middle;
        else if (cp > entry->last)
            first = middle + 1;
        else {
            for (unsigned i = 0; i < entry->length; ++i)
                mapped[i] = entry->mapped[i];
            mapped[0] += cp - entry->first;
            return entry->length;
        }
    }
    mapped[0] = cp;
    return 1;
}

static int meo_case_has_property(const MeoCaseRange *ranges, size_t count, uint32_t cp) {
    size_t first = 0;
    while (first < count) {
        size_t middle = first + (count - first) / 2;
        if (cp < ranges[middle].first)
            count = middle;
        else if (cp > ranges[middle].last)
            first = middle + 1;
        else
            return 1;
    }
    return 0;
}

static int meo_case_is_cased(uint32_t cp) {
    return meo_case_has_property(meo_case_cased, MEO_CASE_COUNT(meo_case_cased), cp);
}

static int meo_case_is_ignorable(uint32_t cp) {
    return meo_case_has_property(meo_case_case_ignorable, MEO_CASE_COUNT(meo_case_case_ignorable), cp);
}

static int meo_case_followed_by_cased(MeoTextSpan text, size_t offset) {
    while (offset < text.length) {
        uint32_t cp;
        offset += meo_text_decode(text.bytes + offset, &cp);
        if (!meo_case_is_ignorable(cp))
            return meo_case_is_cased(cp);
    }
    return 0;
}

static int meo_case_emit(const struct meo_string_sink *result, MeoTextSpan text, size_t offset, uint32_t cp,
                         const MeoCaseMapping *table, size_t count, int preceding_cased) {
    uint32_t mapped[3];
    unsigned length = meo_case_map(table, count, cp, mapped);
    if (table == meo_case_lower && cp == 0x03a3 && preceding_cased && !meo_case_followed_by_cased(text, offset))
        mapped[0] = 0x03c2;
    for (unsigned i = 0; i < length; ++i)
        if (!meo_text_append_scalar(result, mapped[i])) return 0;
    return 1;
}

static void meo_text_convert_case(const struct meo_string_sink *result, MeoTextSpan text, const MeoCaseMapping *table, size_t count) {
    int preceding_cased = 0;
    for (size_t offset = 0; offset < text.length;) {
        uint32_t cp;
        offset += meo_text_decode(text.bytes + offset, &cp);
        if (!meo_case_emit(result, text, offset, cp, table, count, preceding_cased)) return;
        if (table == meo_case_lower && !meo_case_is_ignorable(cp))
            preceding_cased = meo_case_is_cased(cp);
    }
}

static void meo_text_to_lower(const struct meo_string_sink *result, MeoTextSpan text) {
    meo_text_convert_case(result, text, meo_case_lower, MEO_CASE_COUNT(meo_case_lower));
}

static void meo_text_to_upper(const struct meo_string_sink *result, MeoTextSpan text) {
    meo_text_convert_case(result, text, meo_case_upper, MEO_CASE_COUNT(meo_case_upper));
}

static void meo_text_to_title(const struct meo_string_sink *result, MeoTextSpan text) {
    meo_text_convert_case(result, text, meo_case_title, MEO_CASE_COUNT(meo_case_title));
}

typedef struct {
    MeoTextSpan text;
    size_t offset;
    uint32_t mapped[3];
    unsigned index, length;
} MeoFoldCursor;

static uint32_t meo_case_next_folded_scalar(MeoFoldCursor *cursor) {
    if (cursor->index == cursor->length) {
        if (cursor->offset == cursor->text.length)
            return 0x110000;
        uint32_t cp;
        cursor->offset += meo_text_decode(cursor->text.bytes + cursor->offset, &cp);
        cursor->index = 0;
        cursor->length = meo_case_map(meo_case_fold, MEO_CASE_COUNT(meo_case_fold), cp, cursor->mapped);
    }
    return cursor->mapped[cursor->index++];
}

static _Bool meo_text_equal_fold(MeoTextSpan left, MeoTextSpan right) {
    MeoFoldCursor a = {.text = left}, b = {.text = right};
    for (;;) {
        uint32_t cp = meo_case_next_folded_scalar(&a);
        if (cp != meo_case_next_folded_scalar(&b))
            return 0;
        if (cp == 0x110000)
            return 1;
    }
}

#undef MEO_CASE_COUNT

#endif
