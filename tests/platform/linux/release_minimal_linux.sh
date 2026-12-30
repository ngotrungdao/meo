#!/bin/sh
# The harness uses bwrap on the host. The new filesystem has only Meo,
# a shell for the Clang launcher, the system loader, libc and libm.
set -eu
test "$#" = 1 && test -x "$1/meo" && test -x "$1/llvm/bin/clang" || exit 2
exec bwrap --die-with-parent --unshare-net --unshare-pid --clearenv \
    --ro-bind "$1" /meo --dev /dev --proc /proc --tmpfs /tmp \
    --ro-bind /bin/sh /bin/sh \
    --ro-bind /lib64/ld-linux-x86-64.so.2 /lib64/ld-linux-x86-64.so.2 \
    --ro-bind /lib/x86_64-linux-gnu/libc.so.6 /lib/x86_64-linux-gnu/libc.so.6 \
    --ro-bind /lib/x86_64-linux-gnu/libm.so.6 /lib/x86_64-linux-gnu/libm.so.6 \
    --setenv HOME /tmp --setenv PATH /bin --chdir /tmp /bin/sh -eu <<'EOF'
for tool in python python3 git cc clang ld.lld lldb-dap; do
    if command -v "$tool"; then exit 1; fi
done
/meo/meo create cli fresh
cd fresh
/meo/meo check
/meo/meo build
test "$(/meo/meo run -- 'two words')" = 'Hello, two words!'
/meo/meo build --debug
test -s build/debug/fresh.meodbg.json
printf '%s\n' 'module fresh;' 'void main() { missing(); }' >src/fresh/main.meo
if /meo/meo build >out 2>err; then exit 1; fi
error=$(while IFS= read -r line; do printf '%s\n' "$line"; done <err)
case "$error" in *ALARM*) printf '%s\n' "$error" >&2; exit 33;; *main.meo:2*missing*) ;; *) printf '%s\n' "$error" >&2; exit 1;; esac
test "$(build/fresh restored)" = 'Hello, restored!'
printf '%s\n' 'PASS isolated offline Linux project, debug map, first diagnostic and preserved output'
EOF
