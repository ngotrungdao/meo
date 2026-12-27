#include "bindings.h"
#include <stdio.h>
int main(void) {
    void *owner = NULL;
    int failure = 0;
#define CHECK(x) do { if (!(x)) { failure = __LINE__; goto done; } } while (0)
    for (int i = 1; i <= 2; ++i) {
        owner = button_open(i);
        CHECK(!owner && !button_live());
    }
    owner = button_open(0);
    CHECK(owner && mb_DemoButton_c_defaultValue().integer == 21);
    CHECK(mb_DemoButton_i_value(owner).integer == 21);
    CHECK(!mb_DemoButton_i_setValue_(owner, 41).status);
    CHECK(mb_DemoButton_i_add_to_(owner, -1, 43).integer == 42);
    CHECK(mb_DemoButton_i_matchesNumber_(owner, 41).integer == 1);
    CHECK(mb_DemoButton_i_matchesNumber_(owner, -1).integer == 0);
    CHECK(mb_DemoButton_i_scale_by_(owner, 1.625f, 2.0).real == 3.25);
    struct MbAnswer bad = mb_DemoButton_i_add_to_(owner, 1, INT64_MAX);
    CHECK(bad.status == -4 && !bad.integer && !bad.real);
    CHECK(mb_DemoButton_i_value(owner).integer == 41);
done:
    button_close(owner);
    if (failure || button_live()) {
        fprintf(stderr, "client.c:%d native imbalance %d\n", failure, button_live());
        return 1;
    }
    return 0;
}
