#!/bin/sh
# Runs PC unit tests whose code has ARM DSP paths (ACLE intrinsics, inline asm) as real ARM code:
# armv7-a Thumb-2 under qemu-arm user mode, in a throwaway ubuntu:24.04 container. SHADD16,
# SMLALD, SMLALDX and PKHBT are the same Thumb-2 instructions as on the Cortex-M4, so this checks
# that the board path gives exactly what the C fallbacks give on the PC (the normal host tests run
# only the C fallbacks). Usage, from the repository root (Git Bash or Linux):
#   sh tools/qemu/test_dsp_arm.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
case "$(uname -s)" in MINGW*|MSYS*) ROOT=$(cd "$ROOT" && pwd -W) ;; esac
MSYS_NO_PATHCONV=1 docker run --rm -v "$ROOT:/workspace:ro" ubuntu:24.04 sh -eu -c '
apt-get update -qq >/dev/null
DEBIAN_FRONTEND=noninteractive apt-get install -y -qq gcc-arm-linux-gnueabihf qemu-user >/dev/null
CC=arm-linux-gnueabihf-gcc
FLAGS="-march=armv7-a -mthumb -mfpu=vfpv3-d16 -mfloat-abi=hard -O2 -std=c11 -Wall -Wextra -Werror -static"
echo | $CC $FLAGS -dM -E - | grep -q "__ARM_FEATURE_DSP 1" || { echo "no __ARM_FEATURE_DSP"; exit 1; }
A=/workspace/firmware/app
$CC $FLAGS -I$A/modem -I/workspace/firmware/tests -o /tmp/test_bpf_fir \
    /workspace/firmware/tests/test_bpf_fir.c $A/modem/bpf_fir.c -lm
for i in shadd16 smlald smlaldx pkhbt; do
    arm-linux-gnueabihf-objdump -d /tmp/test_bpf_fir | grep -q "	$i	" || { echo "no $i in the ARM build"; exit 1; }
done
qemu-arm /tmp/test_bpf_fir
'
