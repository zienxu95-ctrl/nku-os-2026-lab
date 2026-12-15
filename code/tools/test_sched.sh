#!/bin/sh
set -eu
cd "$(dirname "$0")/.."

sched_test_dir=$(mktemp -d /tmp/lab6-sched.XXXXXX)
cleanup() {
    rm -f "$sched_test_dir/test_sched"
    rmdir "$sched_test_dir"
}
trap cleanup EXIT

"${HOSTCC:-gcc}" -std=gnu99 -D__riscv_xlen=64 -fno-builtin -nostdinc \
    -Wall -Wextra -Werror -Wno-unused-parameter \
    -ffunction-sections -fdata-sections \
    -Ilibs -Ikern/process -Ikern/trap -Ikern/mm -Ikern/debug \
    -Ikern/schedule -Ikern/sync -Ikern/driver \
    tools/test_sched.c kern/process/tools/test_lab6.c \
    kern/schedule/default_sched.c kern/schedule/fifo_sched.c \
    kern/schedule/sjf_sched.c kern/schedule/default_sched_stride.c \
    -Wl,--gc-sections \
    -o "$sched_test_dir/test_sched"
"$sched_test_dir/test_sched" "$@"
