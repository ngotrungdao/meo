#ifndef IMAGE_H
#define IMAGE_H

/* Stand-in for the vendor's public header. The arrays stay entirely in C. */
struct ImageRow { int samples[2]; };
struct Image {
    int serial;
    struct ImageRow rows[2];
};

static inline struct Image flip_image(struct Image image) {
    struct ImageRow first = image.rows[0];
    image.rows[0] = image.rows[1];
    image.rows[1] = first;
    return image;
}

#endif
