#ifndef SNAPSHOT_API_H
#define SNAPSHOT_API_H

struct SamplePair { int left, right; };
struct Snapshot {
    int serial;
    struct SamplePair top, bottom;
};
struct Snapshot flip_snapshot(struct Snapshot value);

#endif
