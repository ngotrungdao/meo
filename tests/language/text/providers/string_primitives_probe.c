/* Compile with the same generated runtime and allocation ledger as UTF-8 tests. */
#define MEO_ALLOCATION_PROBE_ENTRY unused_fixture_entry
#include "../../../memory/allocations/providers/allocation_probe.c"
#include <assert.h>

int main(void) {
    if (atexit(check_cleanup)) return 99;
    MeoString literal = meo_string_literal("unchanged");
    MeoString text = meo_string_copy(literal);
    assert(text.bytes == literal.bytes && !text.capacity && !attempts);

    /* A mutable borrow must never escape through the literal shortcut. */
    char input[] = {'A', 0, 'B'};
    MeoString span = meo_string_view(input, sizeof input);
    MeoString owned = meo_string_materialize(span);
    input[0] = 'X';
    assert(owned.length == 3 && !memcmp(owned.bytes, "A\0B\0", 4));
    MeoString empty = meo_native_cstring((MeoString){0});
    assert(empty.bytes && !empty.bytes[0] && empty.capacity == 1);
    meo_string_release(&empty);

    fail_at = attempts + 1;
    assert(!meo_string_try_clone(&empty, owned));
    assert(!empty.bytes && !empty.length && !empty.capacity && owned.bytes[0] == 'A');
    fail_at = 0;
    MeoString copy = meo_string_copy(owned);
    assert(copy.bytes != owned.bytes && meo_string_equal(copy, owned));
    meo_string_replace(&text, meo_string_take(&copy));
    assert(!copy.bytes && !copy.length && !copy.capacity);
    assert(meo_string_equal(text, owned));

    /* The suffix aliases the old allocation. Failure leaves it intact. */
    MeoString suffix = meo_string_view(text.bytes + 1, 2);
    const char *original = text.bytes;
    fail_at = attempts + 1;
    assert(!meo_string_try_append(&text, suffix));
    assert(text.bytes == original && meo_string_equal(text, owned));
    fail_at = 0;
    meo_string_append(&text, suffix);
    assert(text.length == 5 && !memcmp(text.bytes, "A\0B\0B\0", 6));
    meo_string_append(&text, text);
    assert(text.length == 10 && !memcmp(text.bytes, text.bytes + 5, 5));
    original = text.bytes;
    meo_string_append(&text, meo_string_literal("!"));
    assert(text.bytes == original && text.length == 11 && !text.bytes[11]);
    unsigned before = attempts;
    assert(!meo_string_try_append(&text, (MeoString){"", SIZE_MAX, 0}));
    assert(!meo_string_try_materialize(&empty, (MeoString){"", SIZE_MAX, 0}));
    assert(before == attempts && !empty.bytes && text.bytes == original);

    /* One exact reservation covers every append, including a borrowed prefix. */
    assert(!meo_string_try_init(&empty, SIZE_MAX));
    assert(attempts == before);
    fail_at = attempts + 1;
    assert(!meo_string_try_init(&empty, 9));
    assert(!empty.bytes && !empty.length && !empty.capacity);
    fail_at = 0;
    before = attempts;
    assert(meo_string_try_init(&empty, 9));
    assert(empty.capacity == 10 && !empty.length && !empty.bytes[0]);
    meo_string_append(&empty, owned);
    meo_string_append(&empty, empty);
    meo_string_append(&empty, meo_string_view(empty.bytes, 3));
    assert(attempts == before + 1 && empty.length == 9);
    assert(!memcmp(empty.bytes, "A\0BA\0BA\0B\0", 10));
    meo_string_release(&empty);

    meo_string_replace(&text, meo_string_take(&owned));
    meo_string_append_char4(&text, 0x1f600);
    assert(text.length == 7 && !memcmp(text.bytes + 3, "\xf0\x9f\x98\x80", 4));
    meo_string_release(&text);
    meo_string_release(&text);
    meo_string_release(&owned);
    assert(!text.bytes && !text.capacity && !text.length);
    puts("PASS string primitives, ownership, aliasing and rollback");
    return 0;
}
