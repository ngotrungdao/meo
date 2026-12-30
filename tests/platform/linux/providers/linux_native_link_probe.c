#include "../../../../driver/common/native_units.h"
_Thread_local NativeUnits meo_link_units;
#include "host/linux/native_linux_libraries.h"
#include "host/linux/native_linux_link.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    if ((argc != 5 && argc != 6) || (argc == 6 && strcmp(argv[5], "--mutate")))
        return 2;
    FILE *symbols = tmpfile();
    if (!symbols)
        return 2;
    if (fprintf(symbols, "%s 1 1\n", argv[4]) < 0) {
        fclose(symbols);
        return 2;
    }
    const char *libraries[] = {argv[2]};
    LinuxNativeSnapshots *snapshots = NULL;
    int ok = meo_stage_linux_libraries(symbols, libraries, 1, &snapshots);
    if (ok && argc == 6) {
        FILE *input = fopen(argv[2], "wb");
        if (!input) {
            ok = 0;
        } else {
            int written = fputs("changed", input) != EOF;
            if (fclose(input))
                written = 0;
            if (!written)
                ok = 0;
        }
    }
    if (ok)
        ok = meo_link_linux_native(argv[1], argv[3], symbols, snapshots);
    if (!meo_release_linux_snapshots(snapshots))
        ok = 0;
    if (fclose(symbols))
        ok = 0;
    return ok ? 0 : 1;
}
