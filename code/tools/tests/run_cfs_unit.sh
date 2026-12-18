#!/bin/sh
# Compile and run host-side unit tests for the simplified CFS scheduler.
set -eu

TEST_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
CODE_DIR=$(CDPATH= cd -- "$TEST_DIR/../.." && pwd)
BUILD_DIR=${TMPDIR:-/tmp}/lab6_cfs_unit

rm -rf "$BUILD_DIR"
mkdir -p "$BUILD_DIR"

CC=${HOSTCC:-gcc}
INCLUDES="-I$TEST_DIR/stubs -I$CODE_DIR/kern/schedule -I$CODE_DIR/libs"

$CC -std=gnu99 -Wall -Werror $INCLUDES \
    -c "$CODE_DIR/kern/schedule/default_sched_cfs.c" \
    -o "$BUILD_DIR/default_sched_cfs.o"
$CC -std=gnu99 -Wall -Werror $INCLUDES \
    "$TEST_DIR/test_cfs_unit.c" "$BUILD_DIR/default_sched_cfs.o" \
    -o "$BUILD_DIR/test_cfs_unit"

"$BUILD_DIR/test_cfs_unit"
