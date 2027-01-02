"""Fixture-specific source transformation for the test-only status experiment."""

def lower_fixture(source):
    replacements = (
        ("unsafe { meo_probe_task_check(0); }",
         "int64 auto_status_0;\n"
         "    unsafe { auto_status_0 = meo_probe_task_check(0); }\n"
         "    if (auto_status_0 != 0) { return auto_status_0; }"),
        ("task_operation();",
         "int64 auto_status_1 = task_operation();\n"
         "                    if (auto_status_1 != 0) { return auto_status_1; }"),
        ("unsafe { meo_probe_task_check(1); }",
         "int64 auto_status_2;\n"
         "                unsafe { auto_status_2 = meo_probe_task_check(1); }\n"
         "                if (auto_status_2 != 0) { return auto_status_2; }"),
        ("unsafe { meo_probe_task_check(2); }",
         "unsafe { auto_cleanup = meo_probe_task_check(2); }"),
        ("unsafe { meo_probe_task_check(3); }",
         "unsafe { auto_primary_cleanup = meo_probe_task_check(3); }"),
        ("int64 task_body() {",
         "int64 task_body() {\n    int64 auto_cleanup = 0;\n"
         "    int64 auto_primary_cleanup = 0;"),
        ("} catch (Failure errorValue) { // AUTO_PRIMARY_STATUS",
         "} catch (Failure errorValue) {\n"
         "                if (auto_primary_cleanup != 0) { return auto_primary_cleanup; }"),
        ("return 0; // AUTO_CLEANUP_RETURN",
         "if (auto_cleanup != 0) { return auto_cleanup; }\n    return 0;"),
        ("task_body();",
         "int64 auto_status_3 = task_body();\n"
         "    if (auto_status_3 != 0) { return auto_status_3; }"),
    )
    for before, after in replacements:
        if source.count(before) != 1:
            raise ValueError(f"expected exactly one fixture marker: {before}")
        source = source.replace(before, after, 1)
    return source
