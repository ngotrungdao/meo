/* program.c provides the generated copy and destruction helpers for Label. */
static int probe_managed_struct_copy(void) {
    vo_struct_4c6162656c source = {0};
    vo_struct_4c6162656c destination = {0};
    vo_string_append(&source.vo_field_765f6c656674, vo_string_literal("source-left"));
    vo_string_append(&source.vo_field_765f7269676874, vo_string_literal("source-right"));
    vo_string_append(&destination.vo_field_765f6c656674, vo_string_literal("destination-left"));
    vo_string_append(&destination.vo_field_765f7269676874, vo_string_literal("destination-right"));
    vo_struct_4c6162656c previous_source = source;
    vo_struct_4c6162656c previous_destination = destination;
    size_t baseline = live_count;
    int status = 0;

    for (unsigned field = 1; field <= 2; field++) {
        fail_at = attempts + field;
        int copied = vo_struct_try_copy_4c6162656c(&destination, &source);
        fail_at = 0;
        if (copied || live_count != baseline ||
            source.vo_field_765f6c656674.bytes != previous_source.vo_field_765f6c656674.bytes ||
            source.vo_field_765f7269676874.bytes != previous_source.vo_field_765f7269676874.bytes ||
            destination.vo_field_765f6c656674.bytes != previous_destination.vo_field_765f6c656674.bytes ||
            destination.vo_field_765f7269676874.bytes != previous_destination.vo_field_765f7269676874.bytes ||
            !vo_string_equal(source.vo_field_765f6c656674, vo_string_literal("source-left")) ||
            !vo_string_equal(source.vo_field_765f7269676874, vo_string_literal("source-right")) ||
            !vo_string_equal(destination.vo_field_765f6c656674, vo_string_literal("destination-left")) ||
            !vo_string_equal(destination.vo_field_765f7269676874, vo_string_literal("destination-right"))) {
            status = 81;
            break;
        }
    }
    if (!status &&
        (!vo_struct_try_copy_4c6162656c(&destination, &source) || live_count != baseline ||
         !vo_struct_equal_4c6162656c(destination, source) ||
         destination.vo_field_765f6c656674.bytes == source.vo_field_765f6c656674.bytes ||
         destination.vo_field_765f7269676874.bytes == source.vo_field_765f7269676874.bytes))
        status = 82;
    vo_struct_drop_4c6162656c(&destination);
    vo_struct_drop_4c6162656c(&source);
    if (!status && live_count)
        status = 83;
    return status;
}
