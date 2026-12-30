#ifndef SAMPLE_EVENTS_H
#define SAMPLE_EVENTS_H

/* Only the queue's owner and the copied, tagged value cross the C boundary. */
struct EventQueue;
struct EventSample { int kind; int first; int second; };
struct EventQueue *sample_open(int capacity);
void sample_close(struct EventQueue *);
struct EventSample sample_poll(struct EventQueue *);
int sample_live(void);
int sample_releases(void);
int sample_fixed(int);

#endif
