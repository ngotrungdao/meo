#include "model.h"
#include <stdatomic.h>
/* No training. Loading supplied weights must not advance the host RNG. */
#define GENANN_RANDOM() 0.5
#include "genann.c"

/* genann_init writes a global sigmoid table even for ReLU models. */
static atomic_flag initializing = ATOMIC_FLAG_INIT;
uint8_t *ga_new(void) {
    while (atomic_flag_test_and_set(&initializing)) {}
    genann *model = genann_init(2,1,2,1);
    atomic_flag_clear(&initializing);
    if (!model) return NULL;
    model->activation_hidden = genann_act_relu;
    model->activation_output = genann_act_linear;
    return (uint8_t *)model;
}
void ga_drop(uint8_t *owner) { genann_free((genann *)owner); }

int64_t ga_weight(void *owner, int64_t index, double value) {
    genann *model = owner;
    if (index < 0 || index >= model->total_weights || !(value >= -10000 && value <= 10000)) return -1;
    /* Each Meo row is [bias, w0, w1]. Genann subtracts its bias. */
    model->weight[index] = index % 3 ? value : -value;
    return 0;
}
double ga_run(void *owner, double x, double y) {
    const double input[] = {x,y};
    return genann_run(owner,input)[0];
}
