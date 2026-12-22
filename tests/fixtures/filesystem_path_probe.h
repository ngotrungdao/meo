/* Exercise all ordinary C entry points, including invalid bytes that
   cannot be constructed as a managed string. Each call consumes scratch. */
static int rejects_path(const char *path, size_t n, int64_t code) {
    union { int64_t align; char bytes[64]; } scratch;
    char *state = scratch.bytes;
    unsigned char byte = 0;
    for (int op = 0; op < 14; ++op) {
        memcpy(state, path, n);
        int64_t status;
        switch (op) {
        case 0: status = vo4FsRead(state, n, &byte, 1, 0); break;
        case 1: status = vo4FsWrite(state, n, &byte, 1, 1, 0); break;
        case 2: status = vo4FsCreate(state, n); break;
        case 3: status = vo4FsTruncate(state, n, 0); break;
        case 4: status = vo4FsInfo(state, n); break;
        case 5: status = vo4FsWriteText(state, n, &byte, 1); break;
        case 6: status = vo4FsSaveSpace(state, n); break;
        case 7: case 8: case 9: status = vo4FsPath(state, n, op - 7); break;
        case 10: case 11: {
            char other[64] = "valid";
            if (op == 10) status = vo4FsRename(state, n, other, 5);
            else {
                status = vo4FsRename(other, 5, state, n);
                memcpy(state, other, 32);
            }
            break;
        }
        case 12: {
            unsigned char entry[4096];
            if (vo4FsDirOpen(state, n, entry, 1, 1)) return 0;
            status = vo4FsField(state, 2);
            break;
        }
        default:
            if (vo4FsOpenText(state, n, 10)) return 0;
            status = vo4FsField(state, 2);
            break;
        }
        if (status != -FS_ERR_PATH || vo4FsField(state, 0) != code ||
            vo4FsField(state, 3) != 0) return 0;
    }
    return 1;
}
