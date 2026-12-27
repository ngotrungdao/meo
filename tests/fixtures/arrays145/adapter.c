#include "api.h"
#include "image.h"
#include <stddef.h>

/* Some C99 system headers emulate _Static_assert with a negative-width
   bitfield and discard the message. Use Clang's assertion diagnostic. */
#ifdef _Static_assert
#undef _Static_assert
#endif

/* Compare the selected vendor declaration to the adapter's contract using
   the target compiler. Equal byte counts alone would miss signedness drift. */
_Static_assert(__builtin_types_compatible_p(__typeof__(((struct ImageRow *)0)->samples), int[2]),
               "image sample type or count changed");
_Static_assert(__builtin_types_compatible_p(__typeof__(((struct Image *)0)->rows), struct ImageRow[2]),
               "image row type or count changed");
_Static_assert(offsetof(struct Image, rows[1]) - offsetof(struct Image, rows[0]) == sizeof(struct SamplePair),
               "image row stride changed");
_Static_assert(offsetof(struct ImageRow, samples[1]) - offsetof(struct ImageRow, samples[0]) == sizeof(int),
               "image sample stride changed");
_Static_assert(_Alignof(struct ImageRow) == _Alignof(struct SamplePair) &&
               _Alignof(struct Image) == _Alignof(struct Snapshot), "image alignment changed");
_Static_assert(sizeof(struct ImageRow) == sizeof(struct SamplePair) &&
               sizeof(struct Image) == sizeof(struct Snapshot), "image size changed");
_Static_assert(offsetof(struct Image, serial) == offsetof(struct Snapshot, serial) &&
               offsetof(struct Image, rows[0]) == offsetof(struct Snapshot, top) &&
               offsetof(struct Image, rows[1]) == offsetof(struct Snapshot, bottom) &&
               offsetof(struct ImageRow, samples[0]) == offsetof(struct SamplePair, left) &&
               offsetof(struct ImageRow, samples[1]) == offsetof(struct SamplePair, right),
               "image offset changed");

/* Use explicit value copies even when both records have identical layouts.
   Passing one record as the other would break C's type and aliasing rules. */
struct Snapshot flip_snapshot(struct Snapshot value) {
    struct Image image = {
        .serial = value.serial,
        .rows = {
            {.samples = {value.top.left, value.top.right}},
            {.samples = {value.bottom.left, value.bottom.right}}
        }
    };
    struct Image result = flip_image(image);
    return (struct Snapshot){
        result.serial,
        {result.rows[0].samples[0], result.rows[0].samples[1]},
        {result.rows[1].samples[0], result.rows[1].samples[1]}
    };
}
