#!/bin/sh
# AFSK 1200 receiver benchmark: our wav_decode vs Dire Wolf atest on WA8LMF TNC Test CD
# tracks 1-4. Run from the repository root (Git Bash on Windows, or any POSIX shell
# with Docker):
#
#   sh tools/bench/bench.sh                # tracks 1 2 3 4
#   TRACKS="1 2" sh tools/bench/bench.sh   # a subset
#
# Data (git-ignored, never committed) lives in firmware/tests/data/:
#   iso/TNC_Test_2.iso  WA8LMF TNC Test CD v2.0, http://wa8lmf.net/TNCtest/TNC_Test_2.iso
#                       (~250 MB; download it by hand)
#   track1.wav          01_40-Mins-Traffic -on-144.39.flac      (flat discriminator audio)
#   track2.wav          02_100-Mic-E-Bursts-DE-emphasized.flac  (same traffic, de-emphasized;
#                       the file name on the disc is misleading, see README)
#   track3.wav          03_100-Mic-E-Bursts-Flat.flac
#   track4.wav          04_25-MIns-Drive-Test.flac
# Tracks 3 and 4 are held out: the 1200 band-pass parameters were tuned on tracks 1 and 2
# only (tools/bench/tune_bpf.sh refuses other tracks).
# The WAVs are made from the ISO on the first run (16-bit PCM, 44.1 kHz stereo, as on the
# disc). Our decoder is built in the ax25-fw-dev image; Dire Wolf is installed from the
# Ubuntu 24.04 archive into a temporary ubuntu:24.04 container on every run.
set -eu
export MSYS_NO_PATHCONV=1

ROOT=$(pwd -W 2>/dev/null || pwd)
DATA=firmware/tests/data
TRACKS=${TRACKS:-1 2 3 4}

if [ ! -f firmware/tests/wav_decode.c ]; then
    echo "bench.sh: run from the repository root" >&2
    exit 1
fi

# 1. WAV files from the ISO (inside a container: bsdtar + flac); only the missing ones.
need=""
for t in $TRACKS; do
    [ -f "$DATA/track$t.wav" ] || need="$need $t"
done
if [ -n "$need" ]; then
    if [ ! -f "$DATA/iso/TNC_Test_2.iso" ]; then
        echo "bench.sh: $DATA/iso/TNC_Test_2.iso not found;" >&2
        echo "download http://wa8lmf.net/TNCtest/TNC_Test_2.iso there first" >&2
        exit 1
    fi
    echo "Extracting tracks$need from the ISO..." >&2
    docker run --rm -v "$ROOT/$DATA:/data" ubuntu:24.04 sh -c '
        set -e
        apt-get update -qq >/dev/null
        DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
            libarchive-tools flac >/dev/null 2>&1
        mkdir -p /tmp/x && cd /tmp/x
        bsdtar -xf /data/iso/TNC_Test_2.iso Audio-Tracks
        for t in "$@"; do
            case $t in
                1) f="01_40-Mins-Traffic -on-144.39.flac" ;;
                2) f="02_100-Mic-E-Bursts-DE-emphasized.flac" ;;
                3) f="03_100-Mic-E-Bursts-Flat.flac" ;;
                4) f="04_25-MIns-Drive-Test.flac" ;;
                *) echo "no track $t" >&2; exit 1 ;;
            esac
            flac -s -d -f -o /data/track$t.wav "Audio-Tracks/$f"
            chmod a+rw /data/track$t.wav
        done' sh $need
fi

# 2. Our receiver: good-FCS frame count from wav_decode.
echo "Running wav_decode..." >&2
ours=$(docker run --rm -v "$ROOT:/workspace" -w /workspace/firmware ax25-fw-dev sh -c "
    set -e
    cmake -S tests -B /tmp/bt -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
    cmake --build /tmp/bt --target wav_decode >/dev/null
    for t in $TRACKS; do
        if out=\$(/tmp/bt/wav_decode tests/data/track\$t.wav); then
            n=\$(echo \"\$out\" | tail -1 | cut -d' ' -f2)
        else
            echo \"bench: wav_decode failed on track\$t.wav\" >&2
            n=''
        fi
        echo \"\$t \${n:-?}\"
    done")

# 3. Dire Wolf: atest -P A (one demodulator, one slicer: the 90 % reference), plain atest
#    (the default profile; for Dire Wolf 1.7 that is also A) and atest -P A+ (A with
#    several slicers, the variant C analogue). Total = "N packets decoded in ...".
echo "Running Dire Wolf atest (installing direwolf in ubuntu:24.04)..." >&2
dw=$(docker run --rm -v "$ROOT/$DATA:/data:ro" ubuntu:24.04 sh -c "
    set -e
    apt-get update -qq >/dev/null
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends direwolf >/dev/null 2>&1
    echo \"version \$(dpkg-query -W -f='\${Version}' direwolf)\"
    for t in $TRACKS; do
        for p in A default A+; do
            if [ \$p = default ]; then opt=''; else opt=\"-P \$p\"; fi
            n=\$(atest \$opt /data/track\$t.wav 2>&1 | grep -o '[0-9]* packets decoded in' | tail -1 | cut -d' ' -f1)
            echo \"\$t \$p \${n:-?}\"
        done
    done")

ver=$(echo "$dw" | sed -n 's/^version //p')
get_dw() { echo "$dw" | awk -v t="$1" -v p="$2" '$1 == t && $2 == p { print $3 }'; }
get_ours() { echo "$ours" | awk -v t="$1" '$1 == t { print $2 }'; }

echo
echo "Date: $(date +%Y-%m-%d)   Dire Wolf (Ubuntu 24.04 package direwolf): $ver"
echo
printf '%-6s | %5s | %10s | %13s | %10s | %13s\n' track ours "atest -P A" "atest default" "atest -P A+" "ours / -P A"
printf '%-6s-+-%5s-+-%10s-+-%13s-+-%10s-+-%13s\n' ------ ----- ---------- ------------- ---------- -------------
for t in $TRACKS; do
    o=$(get_ours "$t"); a=$(get_dw "$t" A); d=$(get_dw "$t" default); ap=$(get_dw "$t" A+)
    o=${o:-?}
    pct="?"
    if echo "$o" | grep -Eq '^[0-9]+$' && echo "$a" | grep -Eq '^[0-9]+$' && [ "$a" -gt 0 ]; then
        pct=$(awk -v o="$o" -v a="$a" 'BEGIN { printf "%.1f %%", 100 * o / a }')
    fi
    printf '%-6s | %5s | %10s | %13s | %10s | %13s\n' "$t" "$o" "$a" "$d" "$ap" "$pct"
done
