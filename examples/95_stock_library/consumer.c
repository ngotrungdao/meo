#include "stock.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    vo4_context *stock = NULL, *other = NULL;
    vo4_buffer description = {0};
    int64_t count = 0;
    int failed = 0;
    char error[512];
    size_t required = 0;

    if (!vo4_abi_compatible(vo4_p5_stock_abi_version(), vo4_p5_stock_ABI_VERSION)) {
        fputs("Incompatible Vo4 ABI\n", stderr);
        return 1;
    }
    if (vo4_p5_stock_context_create(&stock) != VO4_OK ||
        vo4_p5_stock_context_create(&other) != VO4_OK) {
        fputs("Could not create stock contexts\n", stderr);
        failed = 1;
        goto cleanup;
    }
    if (vo4_p5_stock_adjust(stock, 7, &count) != VO4_OK || count != 7 ||
        vo4_p5_stock_adjust(stock, -2, &count) != VO4_OK || count != 5 ||
        vo4_p5_stock_count(other, &count) != VO4_OK || count != 0) {
        fputs("Stock update or context isolation failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    count = 123;
    if (vo4_p5_stock_adjust(stock, INT64_MIN, &count) != VO4_EXCEPTION || count != 123 ||
        vo4_p5_stock_last_error_message(stock, error, sizeof(error), &required) != VO4_OK ||
        !strstr(error, "StockRangeError") ||
        vo4_p5_stock_adjust(stock, INT64_MAX, &count) != VO4_EXCEPTION || count != 123 ||
        vo4_p5_stock_count(stock, &count) != VO4_OK || count != 5) {
        fputs("Stock range error handling failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    if (vo4_p5_stock_adjust(stock, 999995, &count) != VO4_OK || count != 1000000 ||
        vo4_p5_stock_adjust(stock, 1, &count) != VO4_EXCEPTION ||
        vo4_p5_stock_adjust(stock, -999995, &count) != VO4_OK || count != 5 ||
        vo4_p5_stock_describe(stock, (const unsigned char *)"widget", 6, &description) != VO4_OK ||
        description.length != 9 || memcmp(description.data, "widget: 5", 9)) {
        fputs("Stock limit or description failed\n", stderr);
        failed = 1;
        goto cleanup;
    }
    printf("%.*s\n", (int)description.length, (const char *)description.data);

cleanup:
    if (vo4_p5_stock_buffer_release(&description) != VO4_OK)
        failed = 1;
    if (other && vo4_p5_stock_context_destroy(other) != VO4_OK)
        failed = 1;
    if (stock && vo4_p5_stock_context_destroy(stock) != VO4_OK)
        failed = 1;
    if (failed)
        fputs("Stock example failed\n", stderr);
    return failed;
}
