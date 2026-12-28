#ifndef MEO_STD_FORMAT_H
#define MEO_STD_FORMAT_H
#include <stdint.h>
#include <math.h>

// A binary64 magnitude is m * 2^e. For e < 0 use m * 5^-e with
// -e fractional digits. At most 17 + ceil(1126*log10(5)) digits.
// Do not depend on printf locale, rounding mode or exponent spelling.
static int64_t meoFormatDecimal(double value, int64_t precision, int64_t scientific, void *out) {
    if (!isfinite(value) || precision < 0 || precision > 64) return -1;
    char *s = out;
    if (signbit(value)) *s++ = '-';
    int power = 0;
    uint64_t m = (uint64_t)ldexp(frexp(fabs(value), &power), 53);
    power = m ? power - 53 : 0;
    while (power < 0 && !(m & 1)) { m >>= 1; ++power; }
    uint8_t digits[832];
    int n = 0;
    do { digits[n++] = (uint8_t)(m % 10); m /= 10; } while (m);
    int factor = power < 0 ? 5 : 2;
    for (int step = 0; step < (power < 0 ? -power : power); ++step) {
        int carry = 0;
        for (int i = 0; i < n; ++i) {
            int d = digits[i] * factor + carry;
            digits[i] = (uint8_t)(d % 10);
            carry = d / 10;
        }
        if (carry) digits[n++] = (uint8_t)carry;
    }
    int point = n + (power < 0 ? power : 0);
    int drop = n - (scientific ? 1 : point) - (int)precision;
    if (drop > n) { n = point = 1; digits[0] = 0; }
    else if (drop > 0) {
        int tail = 0;
        for (int i = 0; i < drop - 1; ++i) tail |= digits[i];
        int half = digits[drop - 1];
        int up = half > 5 || (half == 5 && (tail || (drop < n && (digits[drop] & 1))));
        for (int i = 0; i < drop; ++i) digits[i] = 0;
        if (up) {
            int i = drop;
            while (i < n && digits[i] == 9) digits[i++] = 0;
            if (i == n) { digits[n++] = 1; ++point; }
            else ++digits[i];
        }
    }
    int lead = scientific ? 1 : point;
    for (int i = lead > 0 ? lead : 1; i > -precision; --i) {
        if (!i) *s++ = '.';
        int pos = n - lead + i - 1;
        *s++ = (char)('0' + (pos >= 0 && pos < n ? digits[pos] : 0));
    }
    if (scientific) {
        int exp = point - 1;
        *s++ = 'e';
        *s++ = exp < 0 ? '-' : '+';
        if (exp < 0) exp = -exp;
        if (exp >= 100) *s++ = (char)('0' + exp / 100);
        *s++ = (char)('0' + exp / 10 % 10);
        *s++ = (char)('0' + exp % 10);
    }
    return s - (char *)out;
}
#endif
