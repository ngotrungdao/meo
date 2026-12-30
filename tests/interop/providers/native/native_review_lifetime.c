#include "add.h"
#include <string.h>
#include <stdlib.h>

static int allocations;
static int releases;
static int fail_copy;

int simple_add(int a, int b) { return a + b; }

static void clear_label(TestLabel *label) {
    if (label->owned) {
        free(label->owned);
        ++releases;
    }
    label->owned = NULL;
    label->text = NULL;
}

void save_copy(TestLabel *label, const char *text) {
    size_t length = strlen(text) + 1;
    char *copy = fail_copy ? NULL : (char *)malloc(length);
    if (!copy) return;
    ++allocations;
    memcpy(copy, text, length);
    clear_label(label);
    label->text = label->owned = copy;
}

void save_static(TestLabel *label, const char *text) {
    clear_label(label);
    label->text = text;
}

int exercise_label(const char *text) {
    TestLabel label = {0};
    char stable[] = "stable";
    int ok = 0;
    save_copy(&label, text);
    if (!label.owned || label.text == text || strcmp(label.text, "temporary")) goto done;
    fail_copy = 1;
    save_copy(&label, "must not overwrite");
    fail_copy = 0;
    if (strcmp(label.text, "temporary")) goto done;
    save_static(&label, stable);
    stable[0] = 'S';
    if (label.text != stable || strcmp(label.text, "Stable")) goto done;
    ok = 1;
done:
    clear_label(&label);
    clear_label(&label);
    return ok && allocations == 1 && releases == 1 && !label.text && !label.owned;
}
