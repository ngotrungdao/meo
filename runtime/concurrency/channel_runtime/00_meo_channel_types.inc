typedef struct MeoChannelOp MeoChannelOp;
typedef struct MeoMessage MeoMessage;
typedef struct { MeoChannelOp *first, *last; } MeoChannelQueue;
typedef struct MeoChannel {
    MeoObject header;
    struct MeoChannel *next;
    uint64_t token;
    size_t capacity, limit, count, bytes;
    int closed;
    MeoMessage *first, *last;
    MeoChannelQueue senders, receivers;
} MeoChannel;
static MeoChannel *meo_channels;
static MeoHeap meo_channel_heap;
static void meo_channel_destroy(MeoObject *object);
