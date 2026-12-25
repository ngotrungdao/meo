/* program.c provides the generated copy and destruction helpers for Label. */
static int probe_managed_struct_copy(void) {
    meo_struct_4c6162656c source = {0};
    meo_struct_4c6162656c destination = {0};
    meo_string_append(&source.meo_field_765f6c656674, meo_string_literal("source-left"));
    meo_string_append(&source.meo_field_765f7269676874, meo_string_literal("source-right"));
    meo_string_append(&destination.meo_field_765f6c656674, meo_string_literal("destination-left"));
    meo_string_append(&destination.meo_field_765f7269676874, meo_string_literal("destination-right"));
    meo_struct_4c6162656c previous_source = source;
    meo_struct_4c6162656c previous_destination = destination;
    size_t baseline = live_count;
    int status = 0;

    for (unsigned field = 1; field <= 2; field++) {
        fail_at = attempts + field;
        int copied = meo_struct_try_copy_4c6162656c(&destination, &source);
        fail_at = 0;
        if (copied || live_count != baseline ||
            source.meo_field_765f6c656674.bytes != previous_source.meo_field_765f6c656674.bytes ||
            source.meo_field_765f7269676874.bytes != previous_source.meo_field_765f7269676874.bytes ||
            destination.meo_field_765f6c656674.bytes != previous_destination.meo_field_765f6c656674.bytes ||
            destination.meo_field_765f7269676874.bytes != previous_destination.meo_field_765f7269676874.bytes ||
            !meo_string_equal(source.meo_field_765f6c656674, meo_string_literal("source-left")) ||
            !meo_string_equal(source.meo_field_765f7269676874, meo_string_literal("source-right")) ||
            !meo_string_equal(destination.meo_field_765f6c656674, meo_string_literal("destination-left")) ||
            !meo_string_equal(destination.meo_field_765f7269676874, meo_string_literal("destination-right"))) {
            status = 81;
            break;
        }
    }
    if (!status &&
        (!meo_struct_try_copy_4c6162656c(&destination, &source) || live_count != baseline ||
         !meo_struct_equal_4c6162656c(destination, source) ||
         destination.meo_field_765f6c656674.bytes == source.meo_field_765f6c656674.bytes ||
         destination.meo_field_765f7269676874.bytes == source.meo_field_765f7269676874.bytes))
        status = 82;
    meo_struct_drop_4c6162656c(&destination);
    meo_struct_drop_4c6162656c(&source);
    if (!status && live_count)
        status = 83;
    return status;
}
