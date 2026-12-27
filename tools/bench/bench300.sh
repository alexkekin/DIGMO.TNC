#!/bin/sh
# AFSK 300 baud (HF packet, 1600/1800 Hz) receiver benchmark: our wav_decode vs Dire Wolf
# `atest -B 300` (default mode) on the same generated files. Run from the repository root
# (Git Bash on Windows, or any POSIX shell with Docker):
#
#   sh tools/bench/bench300.sh
#   SEED_BASE=200 sh tools/bench/bench300.sh   # held-out seeds (default SEED_BASE 100)
#
# Test set (git-ignored, regenerated on every run; the generators are deterministic) in
# firmware/tests/data/bench300/:
#   sim_s<sigma>_f<offset>.wav  our gen300 (firmware/tests/gen300_main.c): 100 AX.25 UI frames
#                               of 20..120 bytes, 16-bit mono 48 kHz, mark amplitude 16000,
#                               tuning offset -50/-25/0/+25/+50 Hz, white Gaussian noise of
#                               standard deviation sigma (int16 counts at 48 kHz, saturating),
#                               a fixed seed per file (SEED_BASE + file number 1..15; it
#                               also changes the frame lengths). Dire Wolf's gen_packets
#                               cannot shift the tones, so this is the main set.
#   gp_<rate>.wav               Dire Wolf `gen_packets -B 300 -n 100` (its built-in frames
#                               with noise rising from frame to frame; its only noise option,
#                               and the noise scales with -a, so the two files differ in the
#                               sample rate, 48000 and 44100 Hz). No offset. Checks our
#                               receiver against Dire Wolf's modulator.
# Noise levels: chosen so that both decoders decode only part of the frames at offset 0
# (Dire Wolf from ~90 % down to ~35 %), see README "300 baud benchmark".
#
# Our decoder and gen300 are built in the ax25-fw-dev image; Dire Wolf (gen_packets, atest)
# is installed from the Ubuntu 24.04 archive into a temporary ubuntu:24.04 container on
# every run. Our count is the 300-baud good-FCS frames from `wav_decode` (its line
# "decoded 1200: A 300: B"); the 1200 column must stay 0 (no frame decoded at the wrong
# speed). Dire Wolf's count is "N packets decoded in ..." from atest.
set -eu
export MSYS_NO_PATHCONV=1

ROOT=$(pwd -W 2>/dev/null || pwd)
DATA=firmware/tests/data/bench300
OFFSETS="-50 -25 0 25 50"
SIGMAS="28000 30000 32000"
FRAMES=100
SEED_BASE=${SEED_BASE:-100}

if [ ! -f firmware/tests/gen300_main.c ]; then
    echo "bench300.sh: run from the repository root" >&2
    exit 1
fi
if ! echo "$SEED_BASE" | grep -Eq '^[0-9]+$'; then
    echo "bench300.sh: SEED_BASE must be a non-negative integer" >&2
    exit 1
fi
mkdir -p "$DATA"

# 1. Our generator: the sim_* files (seed SEED_BASE + file number).
echo "Generating the gen300 set..." >&2
docker run --rm -v "$ROOT:/workspace" -w /workspace/firmware ax25-fw-dev sh -c "
    set -e
    cmake -S tests -B /tmp/bt -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build /tmp/bt --target gen300 >/dev/null
    i=0
    for s in $SIGMAS; do
        for f in $OFFSETS; do
            i=\$((i + 1))
            /tmp/bt/gen300 -o tests/data/bench300/sim_s\${s}_f\${f}.wav -n $FRAMES -f \$f -s \$s \
                -seed \$(($SEED_BASE + i)) >/dev/null
        done
    done"

# 2. Dire Wolf: gen_packets files, then atest -B 300 on every file.
echo "Running Dire Wolf gen_packets and atest (installing direwolf in ubuntu:24.04)..." >&2
dw=$(docker run --rm -v "$ROOT/$DATA:/data" ubuntu:24.04 sh -c "
    set -e
    fail() { echo \"\$2\" >&2; echo \"bench300.sh: \$1 failed\" >&2; exit 1; }
    log=\$(apt-get update -qq 2>&1) || fail 'apt-get update' \"\$log\"
    log=\$(DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
        direwolf 2>&1) || fail 'apt-get install direwolf' \"\$log\"
    echo \"version \$(dpkg-query -W -f='\${Version}' direwolf)\"
    for r in 48000 44100; do
        log=\$(gen_packets -B 300 -r \$r -n 100 -o /data/gp_\$r.wav 2>&1) ||
            fail \"gen_packets -r \$r\" \"\$log\"
    done
    chmod a+rw /data/gp_48000.wav /data/gp_44100.wav
    for p in /data/sim_*.wav /data/gp_*.wav; do
        n=\$(atest -B 300 \$p 2>&1 | grep -o '[0-9]* packets decoded in' | tail -1 | cut -d' ' -f1)
        echo \"\$(basename \$p .wav) \${n:-?}\"
    done")

# 3. Our receiver on every file: 1200 and 300 good-frame counts.
echo "Running wav_decode..." >&2
ours=$(docker run --rm -v "$ROOT:/workspace" -w /workspace/firmware ax25-fw-dev sh -c "
    set -e
    cmake -S tests -B /tmp/bt -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build /tmp/bt --target wav_decode >/dev/null
    for p in tests/data/bench300/sim_*.wav tests/data/bench300/gp_*.wav; do
        if out=\$(/tmp/bt/wav_decode -b 300 \$p); then
            set -- \$(echo \"\$out\" | grep '^decoded 1200:')
            echo \"\$(basename \$p .wav) \$3 \$5\"
        else
            echo \"bench300: wav_decode failed on \$p\" >&2
            echo \"\$(basename \$p .wav) ? ?\"
        fi
    done")

ver=$(echo "$dw" | sed -n 's/^version //p')
get_dw() { echo "$dw" | awk -v f="$1" '$1 == f { print $2 }'; }
get_o300() { echo "$ours" | awk -v f="$1" '$1 == f { print $3 }'; }
get_o1200() { echo "$ours" | awk -v f="$1" '$1 == f { print $2 }'; }
isnum() { echo "$1" | grep -Eq '^[0-9]+$'; }
pct() {
    if isnum "$1" && isnum "$2" && [ "$2" -gt 0 ]; then
        awk -v o="$1" -v a="$2" 'BEGIN { printf "%.1f %%", 100 * o / a }'
    elif isnum "$1" && [ "$2" = 0 ]; then
        echo "n/a"
    else
        echo "?"
    fi
}

echo
echo "Date: $(date +%Y-%m-%d)   Dire Wolf (Ubuntu 24.04 package direwolf): $ver"
echo "Commands: gen300 -n $FRAMES -f <offset> -s <sigma> -seed <$SEED_BASE+i, i=1..15>;" \
    "gen_packets -B 300 -r <rate> -n 100; atest -B 300 <file>; wav_decode <file>"
echo
row() { printf '%-18s | %6s | %6s | %5s | %5s | %13s\n' "$@"; }
row file offset sigma ours atest "ours / atest"
row ------------------ ------ ------ ----- ----- -------------
# per-group sums: g0, g25 (+-25), g50 (+-50), sim total, gp total
s_o0=0 s_a0=0 s_o25=0 s_a25=0 s_o50=0 s_a50=0 s_og=0 s_ag=0 wrong=0 bad=0
add() { # group ours atest
    isnum "$2" && isnum "$3" || { bad=1; return 0; }
    eval "s_o$1=\$((s_o$1 + $2)); s_a$1=\$((s_a$1 + $3))"
}
for s in $SIGMAS; do
    for f in $OFFSETS; do
        n="sim_s${s}_f${f}"
        o=$(get_o300 "$n"); a=$(get_dw "$n"); w=$(get_o1200 "$n")
        o=${o:-?}; a=${a:-?}
        if isnum "$w" && [ "$w" -gt 0 ]; then wrong=$((wrong + w)); fi
        row "$n" "$f" "$s" "$o" "$a" "$(pct "$o" "$a")"
        case $f in 0) add 0 "$o" "$a" ;; -25|25) add 25 "$o" "$a" ;; *) add 50 "$o" "$a" ;; esac
    done
done
for r in 48000 44100; do
    n="gp_$r"
    o=$(get_o300 "$n"); a=$(get_dw "$n"); w=$(get_o1200 "$n")
    o=${o:-?}; a=${a:-?}
    if isnum "$w" && [ "$w" -gt 0 ]; then wrong=$((wrong + w)); fi
    row "$n" 0 "ramp" "$o" "$a" "$(pct "$o" "$a")"
    add g "$o" "$a"
done

echo
row2() { printf '%-22s | %5s | %5s | %13s\n' "$@"; }
row2 group ours atest "ours / atest"
row2 ---------------------- ----- ----- -------------
row2 "gen300 offset 0" "$s_o0" "$s_a0" "$(pct "$s_o0" "$s_a0")"
row2 "gen300 offset +-25" "$s_o25" "$s_a25" "$(pct "$s_o25" "$s_a25")"
row2 "gen300 offset +-50" "$s_o50" "$s_a50" "$(pct "$s_o50" "$s_a50")"
t_o=$((s_o0 + s_o25 + s_o50)); t_a=$((s_a0 + s_a25 + s_a50))
row2 "gen300 total" "$t_o" "$t_a" "$(pct "$t_o" "$t_a")"
row2 "gen_packets (offset 0)" "$s_og" "$s_ag" "$(pct "$s_og" "$s_ag")"
row2 "all files" "$((t_o + s_og))" "$((t_a + s_ag))" "$(pct "$((t_o + s_og))" "$((t_a + s_ag))")"
echo
echo "Frames decoded at 1200 baud (must be 0): $wrong"
if [ "$bad" = 1 ]; then
    echo "bench300.sh: some counts are missing (see '?' above); sums exclude them" >&2
fi
