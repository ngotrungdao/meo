#include "stock.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    meo_context *stock = NULL, *other = NULL;
    meo_buffer description = {0};
    int64_t count = 0;
    int failed = 0;
    char error[512];
    size_t required = 0;

    if (!meo_abi_compatible(meo_p5_stock_abi_version(), meo_p5_stock_ABI_VERSION)) {
        fputs("Incompatible Meo ABI\n", stderr);
        return 1;
    }
    if (meo_p5_stock_context_create(&stock) != MEO_OK ||
        meo_p5_stock_context_create(&other) != MEO_OK) {
        fputs("Could not create stock contexts\n", stderr);
        failed = 1;
        goto cleanup;
    }
    if (meo_p5_stock_adjust(stock, 7, &count) != MEO_OK || count != 7 ||
        meo_p5_stock_adjust(stock, -2, &count) != MEO_OK || count != 5 ||
        meo_p5_stock_count(other, &count) != MEO_OK || count != 0) {
        fputs("Stock update or context isolation failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    count = 123;
    if (meo_p5_stock_adjust(stock, INT64_MIN, &count) != MEO_EXCEPTION || count != 123 ||
        meo_p5_stock_last_error_message(stock, error, sizeof(error), &required) != MEO_OK ||
        !strstr(error, "StockRangeError") ||
        meo_p5_stock_adjust(stock, INT64_MAX, &count) != MEO_EXCEPTION || count != 123 ||
        meo_p5_stock_count(stock, &count) != MEO_OK || count != 5) {
        fputs("Stock range error handling failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    if (meo_p5_stock_adjust(stock, 999995, &count) != MEO_OK || count != 1000000 ||
        meo_p5_stock_adjust(stock, 1, &count) != MEO_EXCEPTION ||
        meo_p5_stock_adjust(stock, -999995, &count) != MEO_OK || count != 5 ||
        meo_p5_stock_describe(stock, (const unsigned char *)"widget", 6, &description) != MEO_OK ||
        description.length != 9 || memcmp(description.data, "widget: 5", 9)) {
        fputs("Stock limit or description failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    printf("%.*s\n", (int)description.length, (const char *)description.data);

cleanup:
    if (meo_p5_stock_buffer_release(&description) != MEO_OK)
        failed = 1;
    if (other && meo_p5_stock_context_destroy(other) != MEO_OK)
        failed = 1;
    if (stock && meo_p5_stock_context_destroy(stock) != MEO_OK)
        failed = 1;
    if (failed)
        fputs("Stock example failed\n", stderr);
    return failed;
}
