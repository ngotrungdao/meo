#include "native_linux_libraries.h"
#include "native_linux_link.h"
#include <stdio.h>

int main(int argc, char **argv) {
    if (argc != 5)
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
    int ok = vo4_stage_linux_libraries(symbols, libraries, 1, &snapshots);
    if (ok)
        ok = vo4_link_linux_native(argv[1], argv[3], symbols, snapshots);
    if (!vo4_release_linux_snapshots(snapshots))
        ok = 0;
    if (fclose(symbols))
        ok = 0;
    return ok ? 0 : 1;
}
