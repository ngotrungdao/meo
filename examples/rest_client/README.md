# REST client

Run these commands from this directory with an installed Meo toolchain.
Replace the example URLs with endpoints you control.

```text
meo check
meo build
meo run -- --help
meo run -- --timeout-ms 5000 get https://api.example.com/data data.bin
meo run -- --token-file token.txt post https://api.example.com/messages message.txt reply.json
```

The POST command reads up to 8 KiB of UTF-8 text. For a file containing
`hello`, it sends `{"message":"hello"}` with `Content-Type: application/json`.
The [JSON writer](src/rest_client/client.meo) escapes quotes, line breaks
and other special characters. It has a 64 KiB output budget.

Both commands accept `--token-file FILE` and `--ca FILE`. Put one bearer
token in a private file outside the project, with an optional LF or CRLF
ending. The file can contain up to 2 KiB. Pass only its path to the CLI.
HTTPS uses the platform trust store by default. For a private endpoint,
pass a [trusted CA file](../../docs/stdlib/networking.md) containing one PEM
certificate under 16 KiB with `--ca`. Only anonymous requests
to `http://127.0.0.1` may use plain HTTP. The client follows no redirects
and never retries a request automatically. If a POST is interrupted,
check the server's state before submitting it again.

The client sends and receives data in pieces of up to 4 KiB. It keeps
the complete response in a growable buffer capped at 1 MiB, then uses
`filesystem.saveBytes` to replace the destination atomically. Choose an
output path distinct from the input and credential files. On success
the CLI prints the status and response body length, such as
`HTTP 201 8 bytes`. A partial response or a non-2xx status leaves the
previous file intact.

The transfer deadline defaults to 10,000 ms. Set `--timeout-ms` to a value
from 1 through 2147483647. The deadline covers the HTTP exchange.
Reading inputs and saving the completed file are separate operations.
Exit codes are 0 for success, 2 for a handled input, file or HTTP error,
and 124 for a transfer timeout.

## Two concurrent downloads

```text
meo run -- pair FIRST_URL SECOND_URL OUTPUT_BASE
```

Each task owns a separate client and transfer deadline. The first URL
writes `OUTPUT_BASE.1` and the second writes `OUTPUT_BASE.2`. Reports are
printed in input order. Each file publishes independently after a complete
successful response. A failed pair can leave a completed sibling file.
Only use a common token when both destinations should receive it.

## Verification

From the repository root, replace `<compiler>` with the installed executable.

```text
python -B meow/tests/integration/database/database_rest.py --compiler <compiler>
```

This creates a temporary project, checks and builds it, runs help and
checks local rejections. With explicit permission for bounded loopback
TCP, append `--loopback` to test transfers. The harness creates a temporary
localhost certificate using PowerShell 7 on Windows or OpenSSL on POSIX.
It uses test credentials and two temporary servers on ephemeral ports.

The [harness](../../meow/tests/integration/database/database_rest.py) checks the received
JSON and authorization header, exact binary output across HTTP chunks,
certificate and hostname failures, redirects, size limits, truncation,
timeouts and failed publication. The [recovery program](../../meow/tests/integration/database/database/rest_recovery.meo)
shares the same exchange code. It confirms connection reuse, observes a
stale socket and an interrupted upload, then checks that a new request
works after each failure. The server counts upload prefixes and rejects
unexpected replays. The allocation probe checks successful and failed
runs, including failure while growing the response buffer.

## Tracked resources

These are peak tracked bytes from one revision 65 run per host. The GET
returned 20,484 binary bytes. The recovery column covers the whole
sequence on one client. Buffer occupancy can vary with transport reads.

| Host | JSON POST | Chunked GET | Recovery | Recovery sessions released |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 187,900 | 196,345 | 99,102 | 4/4 |
| WSL Linux x64 | 94,136 | 81,137 | 98,590 | 4/4 |
| Experimental macOS arm64 | 93,992 | 67,468 | 98,406 | 4/4 |

Each host passed the release and debug CLI tests. The instrumented
programs finished with zero live tracked blocks and bytes, balanced worker
operations and all borrowed bytes returned. The harness denied six early
allocations once and then persistently in separate runs. A thirteenth
run denied the first response buffer growth with an active TLS session.
The subsequent authenticated request succeeded.

Linux and macOS used AddressSanitizer and UndefinedBehaviorSanitizer.
Linux also enabled LeakSanitizer. Both POSIX hosts counted four connections
opened and four closed during recovery. Windows has no independent
socket counter here. The ledger excludes provider-private allocations
and does not measure process memory. These local checks leave the
[24A release review](../../docs/roadmap.md#open-work-and-approval-gates) open.
