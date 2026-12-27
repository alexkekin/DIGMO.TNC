#!/bin/sh
# Tuning of the 1200 input band-pass (modem_rx MODEM_RX_BPF_* and MODEM_RX_1200_HPF_HZ) on the
# WA8LMF tracks 1 and 2 ONLY. Tracks 3 and 4 are the held-out set (tools/bench/bench.sh): this
# script never decodes them. Run from the repository root (Git Bash / POSIX sh, Docker):
#
#   sh tools/bench/tune_bpf.sh [--noise] [--bench300] [--ctest] [bits:lo:hi:hpf ...]
#
# Without variants: the grid of docs/superpowers/specs/2026-12-03-rx1200-bpf-design.md
# (bits 3.5/4.4/5/6 x lo 700/800/900 with hi = 3400 - lo x hpf 30/900). Per variant one Release
# build of the PC tools with the constants passed as -D, then one line
#   <bits:lo:hi:hpf> <track1> <track2>
# --noise     also run noise1200 (lines prefixed with the variant)
# --bench300  also decode firmware/tests/data/bench300/*.wav ("<variant> <file> <decoded 1200/300 line>")
# --ctest     also run the modem_rx, autobaud, modem_tx and wav_decode tests ("<variant> ctest <result>")
set -eu
export MSYS_NO_PATHCONV=1
ROOT=$(pwd -W 2>/dev/null || pwd)
if [ ! -f firmware/tests/wav_decode.c ]; then
    echo "tune_bpf.sh: run from the repository root" >&2
    exit 1
fi
OPTS=""
while [ $# -gt 0 ]; do
    case $1 in
        --noise|--bench300|--ctest) OPTS="$OPTS $1"; shift ;;
        --*) echo "tune_bpf.sh: unknown option $1" >&2; exit 2 ;;
        *) break ;;
    esac
done
if [ $# -eq 0 ]; then
    for b in 3.5 4.4 5 6; do
        for lo in 700 800 900; do
            for h in 30 900; do
                set -- "$@" "$b:$lo:$((3400 - lo)):$h"
            done
        done
    done
fi
docker run --rm -v "$ROOT:/workspace" -w /workspace/firmware ax25-fw-dev sh -c '
    set -e
    opts=$1; shift
    for v in "$@"; do
        IFS=: read -r b lo hi h <<EOF
$v
EOF
        d=/tmp/tune_$(echo "$v" | tr ":." "__")
        case $b in *.*) bf=${b}f ;; *) bf=${b}.0f ;; esac
        flags="-DMODEM_RX_BPF_BITS=$bf -DMODEM_RX_BPF_LO_HZ=${lo}.0f -DMODEM_RX_BPF_HI_HZ=${hi}.0f -DMODEM_RX_1200_HPF_HZ=${h}.0f"
        cmake -S tests -B "$d" -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_FLAGS=$flags" >/dev/null
        cmake --build "$d" --target wav_decode noise1200 >/dev/null
        t1=$("$d/wav_decode" tests/data/track1.wav | tail -1 | cut -d" " -f2)
        t2=$("$d/wav_decode" tests/data/track2.wav | tail -1 | cut -d" " -f2)
        echo "$v $t1 $t2"
        case $opts in *--noise*)
            "$d/noise1200" | sed "s/^/$v /" ;;
        esac
        case $opts in *--bench300*)
            for f in tests/data/bench300/*.wav; do
                echo "$v $(basename "$f") $("$d/wav_decode" "$f" | tail -2 | head -1)"
            done ;;
        esac
        case $opts in *--ctest*)
            # default build type: the -O3 Release build trips an old -Warray-bounds in test_modem_tx
            cmake -S tests -B "$d.dbg" -G Ninja "-DCMAKE_C_FLAGS=$flags" >/dev/null
            cmake --build "$d.dbg" --target test_modem_rx test_autobaud test_modem_tx test_wav_decode >/dev/null
            if ctest --test-dir "$d.dbg" -R "^(modem_rx|autobaud|modem_tx|wav_decode)\$" >/tmp/ct.log 2>&1; then
                echo "$v ctest pass"
            else
                echo "$v ctest FAIL: $(grep -o "[0-9]* - [a-z_0-9]* (Failed)" /tmp/ct.log | tr "\n" " ")"
            fi ;;
        esac
    done' sh "$OPTS" "$@"
