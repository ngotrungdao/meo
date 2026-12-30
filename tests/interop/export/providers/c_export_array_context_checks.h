/* Included by both C and C++ clients after the generated header. */
static int array_context_checks(void) {
    meo_context *a = NULL, *b = NULL;
    meo_p13_structexports_array_int32 x = {0}, y = {0};
    if (meo_p13_structexports_context_create(&a) ||
        meo_p13_structexports_context_create(&b) ||
        meo_p13_structexports_create_empty_array(a, &x) ||
        meo_p13_structexports_create_empty_array(b, &y))
        return 1;
    meo_p13_structexports_array_int32 x_saved = x, y_saved = y;
    if (x.data || y.data || x.length || y.length || !x._token || !y._token ||
        x.element_size != sizeof(int32_t) || y.element_size != sizeof(int32_t) ||
        meo_p13_structexports_array_release_int32(b, &x) != MEO_INVALID_ARGUMENT ||
        x.data != x_saved.data || x.length != x_saved.length ||
        x.element_size != x_saved.element_size || x._token != x_saved._token ||
        y.data != y_saved.data || y.length != y_saved.length ||
        y.element_size != y_saved.element_size || y._token != y_saved._token ||
        meo_p13_structexports_context_destroy(a) != MEO_BUSY ||
        meo_p13_structexports_context_destroy(b) != MEO_BUSY)
        return 2;
    /* A copy can transfer ownership, but all remaining aliases become stale. */
    if (meo_p13_structexports_array_release_int32(a, &x_saved) ||
        meo_p13_structexports_array_release_int32(a, &x) != MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_array_release_int32(b, &y) ||
        meo_p13_structexports_context_destroy(a) ||
        meo_p13_structexports_context_destroy(b))
        return 3;
    a = NULL;
    if (meo_p13_structexports_context_create(&a) ||
        meo_p13_structexports_create_empty_array(a, &y) ||
        meo_p13_structexports_array_release_int32(a, &x) != MEO_INVALID_ARGUMENT ||
        meo_p13_structexports_context_destroy(a) != MEO_BUSY ||
        meo_p13_structexports_array_release_int32(a, &y))
        return 4;

    meo_p13_structexports_array_float32 f = {0};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c41 sa = {0};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c42 sb = {0};
    if (meo_p13_structexports_create_empty_array(a, &y) ||
        meo_p13_structexports_create_empty_float(a, &f) ||
        meo_p13_structexports_create_empty_small_a(a, &sa) ||
        meo_p13_structexports_create_empty_small_b(a, &sb))
        return 5;
    if (y.element_size != f.element_size || y.element_size != sa.element_size ||
        sa.element_size != sb.element_size)
        return 6;
    meo_p13_structexports_array_float32 wrong_f = {NULL, y.length, y.element_size, y._token};
    meo_p13_structexports_array_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c42 wrong_s = {NULL, sa.length, sa.element_size, sa._token};
    if (meo_p13_structexports_array_release_float32(a, &wrong_f) != MEO_INVALID_ARGUMENT ||
        wrong_f._token != y._token ||
        meo_p13_structexports_array_release_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c42(a, &wrong_s) != MEO_INVALID_ARGUMENT ||
        wrong_s._token != sa._token ||
        meo_p13_structexports_context_destroy(a) != MEO_BUSY ||
        meo_p13_structexports_array_release_int32(a, &y) ||
        meo_p13_structexports_array_release_float32(a, &f) ||
        meo_p13_structexports_array_release_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c41(a, &sa) ||
        meo_p13_structexports_array_release_meo_t7374727563746578706f727473_m7374727563746578706f727473_s536d616c6c42(a, &sb) ||
        meo_p13_structexports_context_destroy(a))
        return 7;
    return 0;
}
