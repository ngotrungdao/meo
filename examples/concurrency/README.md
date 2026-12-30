# Concurrency examples

Use a matching revision 69 compiler and standard packages. Run these
commands from this directory.

```text
meo run
meo run -- measure
```

The [source](src/concurrency/main.meo) starts a producer task, two worker
isolates and a progress channel. Both queues hold at most four integers.
The coordinator drains while the producer sends. Waiting for the producer
before draining could leave both queues full. After 64 replies, the
coordinator closes admission and awaits both workers. The five-second
budget bounds the progress loop. A failed batch drops the remaining
owners and requests cancellation.

The measurement mode checks result equality and ordering and prints
six elapsed times in milliseconds. They cover 256 task launches with
await, two tasks yielding 4,096 times each, 4,096 ordered rendezvous,
one million integer iterations, the same work split between two isolates,
and the sum of 64 owner-drop to cleanup intervals. The clock can report
zero for sub-millisecond intervals.

The [project tests](../../tests/concurrency/tasks/scheduler.py) also run fixture
modes in a temporary project. The files and sample modes create, truncate and remove
`result.txt`. The pipes mode starts its own binary as a child and moves a
line through asynchronous pipe and console operations. Use a disposable
directory for these checks.

See [the package guide](../../docs/guides/concurrency.md) and the
[paired HTTP client](../rest_client/README.md) for request ownership.
