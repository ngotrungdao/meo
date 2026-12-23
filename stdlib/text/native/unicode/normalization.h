#ifndef VO4_TEXT_NORMALIZATION_H
#define VO4_TEXT_NORMALIZATION_H

/* Count first. The caller tracks the workspace across allocation failures
   and owns the independent UTF-8 result. Decomposition depth is UCD-bounded. */
static void vo_decompose(uint32_t cp, int compat, uint32_t *out, size_t *used) {
    if (cp >= 0xac00 && cp < 0xac00 + 11172) {
        unsigned s = cp - 0xac00;
        vo_decompose(0x1100 + s / 588, compat, out, used);
        vo_decompose(0x1161 + s / 28 % 21, compat, out, used);
        if (s % 28) vo_decompose(0x11a7 + s % 28, compat, out, used);
        return;
    }
    size_t lo = 0, hi = VO_LEN(vo_decomp);
    while (lo < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (cp < vo_decomp[m].cp) hi = m;
        else if (cp > vo_decomp[m].cp) lo = m + 1;
        else {
            if (!compat && vo_decomp[m].compat) break;
            for (unsigned i = 0; i < vo_decomp[m].length; ++i)
                vo_decompose(vo_parts[vo_decomp[m].start + i], compat, out, used);
            return;
        }
    }
    if (*used == SIZE_MAX / (2 * sizeof(uint32_t))) vo_text_fail(NULL);
    if (out) out[*used] = cp;
    ++*used;
}

static uint32_t vo_combine(uint32_t a, uint32_t b) {
    if (a - 0x1100u < 19 && b - 0x1161u < 21)
        return 0xac00 + ((a - 0x1100) * 21 + b - 0x1161) * 28;
    if (a - 0xac00u < 11172 && (a - 0xac00) % 28 == 0 && b - 0x11a8u < 27)
        return a + b - 0x11a7;
    size_t lo = 0, hi = VO_LEN(vo_pairs);
    while (lo < hi) {
        size_t m = lo + (hi - lo) / 2;
        if (a == vo_pairs[m].a && b == vo_pairs[m].b) return vo_pairs[m].cp;
        if (a < vo_pairs[m].a || (a == vo_pairs[m].a && b < vo_pairs[m].b)) hi = m;
        else lo = m + 1;
    }
    return 0;
}

/* Stable counting sort bounds the work even for long runs of marks. */
static void vo_order_marks(uint32_t *marks, size_t n, uint32_t *tmp) {
    if (n < 2) return;
    size_t positions[256] = {0};
    for (size_t i = 0; i < n; ++i) ++positions[vo_ccc(marks[i])];
    size_t start = 0;
    for (unsigned i = 0; i < 256; ++i) {
        size_t count = positions[i];
        positions[i] = start;
        start += count;
    }
    for (size_t i = 0; i < n; ++i) tmp[positions[vo_ccc(marks[i])]++] = marks[i];
    memcpy(marks, tmp, n * sizeof *tmp);
}

static size_t vo_expand_text(VoTextSpan text, int compat, uint32_t *out) {
    size_t n = 0;
    for (size_t i = 0; i < text.length;) {
        uint32_t cp;
        i += vo_text_decode(text.bytes + i, &cp);
        vo_decompose(cp, compat, out, &n);
    }
    return n;
}

static void vo_normalize(const struct vo4_string_sink *result, VoTextSpan text, int compat, int compose) {
    if (!text.length) return;
    size_t n = vo_expand_text(text, compat, NULL);
    uint32_t *data = result->scratch(result->context, 2 * n, sizeof(*data));
    if (!data) return;
    vo_expand_text(text, compat, data);
    size_t marks = 0;
    for (size_t i = 0; i <= n; ++i) {
        if (i == n || !vo_ccc(data[i])) {
            vo_order_marks(data + marks, i - marks, data + n);
            marks = i + 1;
        }
    }
    size_t starter = SIZE_MAX, used = 0;
    unsigned previous = 0;
    for (size_t i = 0; i < n; ++i) {
        unsigned cc = vo_ccc(data[i]);
        if (compose && starter != SIZE_MAX && (!previous || previous < cc)) {
            uint32_t combined = vo_combine(data[starter], data[i]);
            if (combined) {
                data[starter] = combined;
                continue;
            }
        }
        if (!cc) starter = used;
        previous = cc;
        data[used++] = data[i];
    }
    for (size_t i = 0; i < used; ++i)
        if (!vo_text_append_scalar(result, data[i])) return;
}

static void vo_text_nfc(const struct vo4_string_sink *r, VoTextSpan t) { vo_normalize(r, t, 0, 1); }
static void vo_text_nfd(const struct vo4_string_sink *r, VoTextSpan t) { vo_normalize(r, t, 0, 0); }
static void vo_text_nfkc(const struct vo4_string_sink *r, VoTextSpan t) { vo_normalize(r, t, 1, 1); }
static void vo_text_nfkd(const struct vo4_string_sink *r, VoTextSpan t) { vo_normalize(r, t, 1, 0); }

#endif
