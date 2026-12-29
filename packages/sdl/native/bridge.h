#ifndef MEO_SDL_BRIDGE_H
#define MEO_SDL_BRIDGE_H
#include <stdint.h>
uint8_t *msdl_open(const char *, int64_t, int64_t, int64_t);
void msdl_drop(uint8_t *);
int64_t msdl_message(void *, int64_t);
int64_t msdl_id(void *);
int64_t msdl_clear(void *, int64_t);
int64_t msdl_line(void *, int64_t, int64_t, int64_t, int64_t, int64_t);
int64_t msdl_rect(void *, int64_t, int64_t, int64_t, int64_t, int64_t);
int64_t msdl_pixel(void *, int64_t, int64_t);
int64_t msdl_present(void *);
int64_t msdl_texture(void *, int64_t, int64_t, int64_t, void *, int64_t, int64_t);
int64_t msdl_update(void *, int64_t, void *, int64_t, int64_t);
int64_t msdl_draw(void *, int64_t, int64_t, int64_t);
int64_t msdl_triangles(void *, int64_t, void *, int64_t, void *, int64_t, int64_t, int64_t,
                       double, double, double, double, double, double);
int64_t msdl_remove(void *, int64_t);
int64_t msdl_recreate(void *);
int64_t msdl_wait(void *, int64_t);
struct MsdlDisplay {
    int64_t id, x, y, width, height;
    int64_t window_width, window_height, pixel_width, pixel_height;
    double density, scale;
    int64_t fullscreen, minimized;
};
struct MsdlDisplay msdl_display(void *);
int64_t msdl_display_count(void *);
int64_t msdl_center(void *, int64_t);
int64_t msdl_resize(void *, int64_t, int64_t);
int64_t msdl_scale(void *, double, double);
int64_t msdl_fullscreen(void *, int64_t);
int64_t msdl_minimize(void *);
int64_t msdl_restore(void *);
int64_t msdl_text_input(void *, int64_t);
struct MsdlEvent {
    int64_t kind, type, window;
    uint64_t timestamp;
    int64_t key, scan, modifiers, repeat;
    int64_t bytes, start, length;
    double x, y, dx, dy;
    int64_t button, clicks;
    uint64_t device, finger;
    int64_t synthetic;
};
struct MsdlEvent msdl_next(void *, int64_t, void *, int64_t);
int64_t msdl_clipboard_read(void *, void *, int64_t);
int64_t msdl_clipboard_write(void *, const char *);
#endif
