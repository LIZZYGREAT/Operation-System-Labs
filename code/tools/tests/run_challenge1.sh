#!/bin/sh
set -eu
cd "$(dirname "$0")/../.."
build=$(mktemp -d)
trap 'rm -f "$build/test" "$build/output"; rmdir "$build"' EXIT
"${HOSTCC:-gcc}" -std=gnu99 -Wall -Werror -Itools/tests/stubs -Ikern/schedule -Ilibs \
    tools/tests/test_challenge1.c kern/schedule/default_sched_batch.c \
    kern/schedule/default_sched_mlfq.c -o "$build/test"
"$build/test"
for policy in fifo sjf mlfq; do
    for invalid in duplicate unqueued; do
        if "$build/test" "$policy" "$invalid" > "$build/output"; then
            echo "Failed to reject $policy $invalid"
            exit 1
        fi
        grep -q '^ASSERT FAILED:' "$build/output"
        echo "$policy rejects $invalid: PASS"
    done
done
