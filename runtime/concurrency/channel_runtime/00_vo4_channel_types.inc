typedef struct VoChannelOp VoChannelOp;
typedef struct VoMessage VoMessage;
typedef struct { VoChannelOp *first, *last; } VoChannelQueue;
typedef struct VoChannel {
    VoObject header;
    struct VoChannel *next;
    uint64_t token;
    size_t capacity, limit, count, bytes;
    int closed;
    VoMessage *first, *last;
    VoChannelQueue senders, receivers;
} VoChannel;
static VoChannel *vo_channels;
static VoHeap vo_channel_heap;
static void vo_channel_destroy(VoObject *object);
