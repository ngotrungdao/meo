#ifndef VO4_LED_DEVICE_H
#define VO4_LED_DEVICE_H

#include "pico/stdlib.h"

#ifdef VO4_LED_CYW43
#include "pico/cyw43_arch.h"
#ifndef CYW43_WL_GPIO_LED_PIN
#error The selected wireless board has no CYW43 LED
#endif
static int led_init(void) {
    if (cyw43_arch_init() != 0) return -1;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
    return 0;
}
static void led_put(int on) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on);
}
#else
#ifndef PICO_DEFAULT_LED_PIN
#error The selected board has no direct GPIO LED
#endif
static int led_init(void) {
    gpio_init(PICO_DEFAULT_LED_PIN);
    gpio_put(PICO_DEFAULT_LED_PIN, 0);
    gpio_set_dir(PICO_DEFAULT_LED_PIN, GPIO_OUT);
    return 0;
}
static void led_put(int on) {
    gpio_put(PICO_DEFAULT_LED_PIN, on);
}
#endif

#endif
