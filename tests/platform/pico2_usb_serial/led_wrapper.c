#include "led/led_device.h"

extern int vo4_generated_main(void);

static void pulse(unsigned on_ms, unsigned off_ms) {
    led_put(1);
    sleep_ms(on_ms);
    led_put(0);
    sleep_ms(off_ms);
}

int main(void) {
    /* No startup or success signal if CYW43 initialization fails. */
    if (led_init() != 0) for (;;) sleep_ms(1000);

    /* A reset repeats these long pulses, never the double-pulse result. */
    for (int i = 0; i < 3; ++i) pulse(600, 600);
    sleep_ms(1500);

    if (vo4_generated_main() != 0) {
        /* Faults may never return here. Nonzero, fault and stall are all
           INCONCLUSIVE/FAIL-NOT-PASS, not distinct observable outcomes. */
        for (;;) sleep_ms(1000);
    }
    /* Only normal return after all Vo4 checks reaches this repeating pattern. */
    for (;;) {
#ifdef VO4_LED_PULSES
        for (int i = 1; i < VO4_LED_PULSES; ++i) pulse(120, 180);
#else
        pulse(120, 180);
#ifdef VO4_LED_INTEROP
        pulse(120, 180);
#endif
#ifdef VO4_LED_BUFFER
        pulse(120, 180);
        pulse(120, 180);
#endif
#endif
        pulse(120, 2000);
    }
}
