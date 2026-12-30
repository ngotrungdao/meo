/* Two slots. Delete notification is synchronous even if user events are off. */
static int notifications;
static void deleting(meo_ui_registry *r, meo_ui_key k, int enabled) {
    if (!meo_ui_deleted(r, 1, k)) abort();
    if (enabled) ++notifications;
}
int registry_test(void) {
    meo_ui_registry a = {0}, b = {0};
    meo_ui_key saved, other, replacement, bad;
    int child = 42, second = 0, third = 1;
    if (!meo_ui_start(&a) || !meo_ui_start(&b) || meo_ui_start(&a)) abort();
    if (!meo_ui_track(&a, 1, &child, &saved) || !meo_ui_track(&b, 1, &second, &other)) abort();
    if (meo_ui_lookup(&a, 1, saved) != &child || meo_ui_lookup(&b, 1, saved) ||
        meo_ui_lookup(&a, 1, other) || meo_ui_lookup(&a, 2, saved) ||
        meo_ui_deleted(&b, 1, saved) || meo_ui_track(&a, 2, &child, &bad)) abort();
    meo_ui_registry copy = a;
    if (meo_ui_lookup(&copy, 1, saved) || meo_ui_deleted(&copy, 1, saved)) abort();
    bad = saved;
    bad.slot = UINT32_MAX;
    if (meo_ui_lookup(&a, 1, bad)) abort();
    bad = saved;
    bad.type = 2;
    if (meo_ui_lookup(&a, 2, bad)) abort();
    deleting(&a, saved, 0);
    if (notifications || meo_ui_lookup(&a, 1, saved)) abort();
    if (!meo_ui_track(&a, 1, &child, &replacement) || saved.slot != replacement.slot ||
        meo_ui_deleted(&a, 1, saved) || meo_ui_lookup(&a, 1, saved)) abort();
    deleting(&a, replacement, 1);
    a.slots[0].generation = UINT32_MAX - 1;
    if (!meo_ui_track(&a, 1, &child, &saved) || saved.generation != UINT32_MAX) abort();
    deleting(&a, saved, 0);
    if (!meo_ui_track(&a, 1, &child, &replacement) || replacement.slot != 1 ||
        meo_ui_track(&a, 1, &third, &bad) || meo_ui_lookup(&a, 1, saved)) abort();
    meo_ui_stop(&a);
    if (meo_ui_lookup(&a, 1, replacement) || !meo_ui_start(&a) ||
        meo_ui_lookup(&a, 1, replacement)) abort();
    meo_ui_stop(&a);
    meo_ui_stop(&b);
    meo_ui_clock = UINT64_MAX;
    return notifications == 1 && !meo_ui_lookup(&b, 1, other) && !meo_ui_start(&a);
}
