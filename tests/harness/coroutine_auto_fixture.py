"""Fixture-specific source transformation for the test-only status experiment."""

def lower_fixture(source):
    replacements = (
        ("unsafe { meo_probe_task_check(0); }",
         "int64 v_auto_status_0;\n"
         "    unsafe { v_auto_status_0 = meo_probe_task_check(0); }\n"
         "    if (v_auto_status_0 != 0) { return v_auto_status_0; }"),
        ("task_operation();",
         "int64 v_auto_status_1 = task_operation();\n"
         "                    if (v_auto_status_1 != 0) { return v_auto_status_1; }"),
        ("unsafe { meo_probe_task_check(1); }",
         "int64 v_auto_status_2;\n"
         "                unsafe { v_auto_status_2 = meo_probe_task_check(1); }\n"
         "                if (v_auto_status_2 != 0) { return v_auto_status_2; }"),
        ("unsafe { meo_probe_task_check(2); }",
         "unsafe { v_auto_cleanup = meo_probe_task_check(2); }"),
        ("unsafe { meo_probe_task_check(3); }",
         "unsafe { v_auto_primary_cleanup = meo_probe_task_check(3); }"),
        ("int64 task_body() {",
         "int64 task_body() {\n    int64 v_auto_cleanup = 0;\n"
         "    int64 v_auto_primary_cleanup = 0;"),
        ("} catch (Failure v_error) { // AUTO_PRIMARY_STATUS",
         "} catch (Failure v_error) {\n"
         "                if (v_auto_primary_cleanup != 0) { return v_auto_primary_cleanup; }"),
        ("return 0; // AUTO_CLEANUP_RETURN",
         "if (v_auto_cleanup != 0) { return v_auto_cleanup; }\n    return 0;"),
        ("task_body();",
         "int64 v_auto_status_3 = task_body();\n"
         "    if (v_auto_status_3 != 0) { return v_auto_status_3; }"),
    )
    for before, after in replacements:
        if source.count(before) != 1:
            raise ValueError(f"expected exactly one fixture marker: {before}")
        source = source.replace(before, after, 1)
    return source
