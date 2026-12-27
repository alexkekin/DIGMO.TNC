#!/bin/sh
# Produce release outputs of the carrier board with KiCad 10 (local kicad-cli if available, else kicad/kicad:10.0 Docker):
#   ERC and DRC (zone refill) must be clean, then
#   <kicad>/gerbers/  Gerbers + Excellon drill + <base>_jlcpcb.zip + PCBA BOM/CPL (upload to JLCPCB)
#   <kicad>/docs/     schematic PDF, BOM CSV (from the Spec/MPN symbol fields), 3D previews
# Both folders are committed to git.
# Usage (Git Bash on Windows or Linux):
#   tools/kicad/jlcpcb.sh
set -e
export MSYS_NO_PATHCONV=1
repo=$(cd "$(dirname "$0")/../.." && pwd -W 2>/dev/null || pwd)
kicad="$repo/hardware/KiCAD"
base="digmo_tnc"

rm -rf "$kicad/gerbers" "$kicad/docs"
mkdir -p "$kicad/gerbers" "$kicad/docs"

_jlcpcb_tmp=""
cleanup_tmp() {
    if [ -n "$_jlcpcb_tmp" ]; then rm -rf "$_jlcpcb_tmp"; fi
}
trap cleanup_tmp EXIT

run_export() {
    local kcli="$1" src_dir="$2" fab_dir="$3" docs_dir="$4" py="$5"
    local sch="$src_dir/${base}.kicad_sch"
    local pcb="$src_dir/${base}.kicad_pcb"
    local tmp_dir
    tmp_dir=$(cd "$(mktemp -d)" && (pwd -W 2>/dev/null || pwd))
    _jlcpcb_tmp="$tmp_dir"

    "$kcli" sch erc --severity-all --exit-code-violations -o "$tmp_dir/erc.rpt" "$sch" \
        || { cat "$tmp_dir/erc.rpt"; exit 1; }
    "$kcli" pcb drc --schematic-parity --severity-all --refill-zones --exit-code-violations \
        -o "$tmp_dir/drc.rpt" "$pcb" || { cat "$tmp_dir/drc.rpt"; exit 1; }

    mkdir -p "$tmp_dir/fab"
    "$kcli" pcb export gerbers --output "$tmp_dir/fab/" \
        --layers F.Cu,B.Cu,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts \
        --subtract-soldermask --no-x2 --no-netlist --check-zones "$pcb"
    "$kcli" pcb export drill --output "$tmp_dir/fab/" --format excellon --drill-origin absolute \
        --excellon-units mm --excellon-zeros-format decimal --excellon-oval-format alternate \
        --excellon-separate-th "$pcb"
    cp "$tmp_dir/fab/"* "$fab_dir/"
    (cd "$tmp_dir/fab" && "$py" -m zipfile -c "$fab_dir/${base}_jlcpcb.zip" *)

    "$kcli" sch export pdf -o "$docs_dir/${base}_schematic.pdf" "$sch"
    "$kcli" sch export bom -o "$docs_dir/${base}_bom.csv" \
        --fields 'Reference,Value,Spec,MPN,Footprint,${QUANTITY}' \
        --labels "References,Value,Spec,MPN,Footprint,Qty" \
        --group-by "Value,Spec,Footprint" --sort-field Reference --exclude-dnp "$sch"
    "$kcli" pcb export pos --format csv --units mm --side both --exclude-dnp \
        -o "$tmp_dir/${base}_pos.csv" "$pcb"
    "$py" "$repo/tools/kicad/gen_jlcpcb_pcba.py" \
        "$docs_dir/${base}_bom.csv" \
        "$tmp_dir/${base}_pos.csv" \
        "$fab_dir/${base}_jlcpcb_bom.csv" \
        "$fab_dir/${base}_jlcpcb_cpl.csv"
    local kicad_3d=""
    if [ -d "/c/Program Files/KiCad/10.0/share/kicad/3dmodels" ]; then
        kicad_3d="C:/Program Files/KiCad/10.0/share/kicad/3dmodels"
    elif [ -d "/usr/share/kicad/3dmodels" ]; then
        kicad_3d="/usr/share/kicad/3dmodels"
    fi
    for side in top bottom; do
        if [ -n "$kicad_3d" ]; then
            WEACT_3DMODEL_DIR="$src_dir/WeAct_lib/WeAct.3dshapes" \
            KICAD10_3DMODEL_DIR="$kicad_3d" \
            KICAD9_3DMODEL_DIR="$kicad_3d" \
            "$kcli" pcb render --side "$side" \
                --width 1600 --height 1200 --quality high --background opaque \
                -o "$docs_dir/${base}_pcb_${side}.png" "$pcb" >/dev/null
        else
            WEACT_3DMODEL_DIR="$src_dir/WeAct_lib/WeAct.3dshapes" \
            "$kcli" pcb render --side "$side" \
                --width 1600 --height 1200 --quality high --background opaque \
                -o "$docs_dir/${base}_pcb_${side}.png" "$pcb" >/dev/null
        fi
    done
    rm -rf "$tmp_dir"
    _jlcpcb_tmp=""
}

local_kcli=""
if [ "${FORCE_DOCKER:-0}" != "1" ]; then
    if command -v kicad-cli >/dev/null 2>&1; then
        local_kcli=$(command -v kicad-cli)
    elif [ -x "/c/Program Files/KiCad/10.0/bin/kicad-cli.exe" ]; then
        local_kcli="/c/Program Files/KiCad/10.0/bin/kicad-cli.exe"
    fi
fi

if [ -n "$local_kcli" ]; then
    py_bin=$(command -v python3 || command -v python)
    run_export "$local_kcli" "$kicad" "$kicad/gerbers" "$kicad/docs" "$py_bin"
else
    docker run --rm -e BASE="$base" -v "$kicad:/src:ro" -v "$repo/tools/kicad:/tools:ro" -v "$kicad/gerbers:/fab" -v "$kicad/docs:/docs" kicad/kicad:10.0 sh -ec '
    cp -r /src /tmp/p && cd /tmp/p && rm -rf gerbers docs
    sch=${BASE}.kicad_sch
    pcb=${BASE}.kicad_pcb

    kicad-cli sch erc --severity-all --exit-code-violations -o /tmp/erc.rpt "$sch" \
        || { cat /tmp/erc.rpt; exit 1; }
    kicad-cli pcb drc --schematic-parity --severity-all --refill-zones --exit-code-violations \
        -o /tmp/drc.rpt "$pcb" || { cat /tmp/drc.rpt; exit 1; }

    kicad-cli pcb export gerbers --output /tmp/fab/ \
        --layers F.Cu,B.Cu,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts \
        --subtract-soldermask --no-x2 --no-netlist --check-zones "$pcb"
    kicad-cli pcb export drill --output /tmp/fab/ --format excellon --drill-origin absolute \
        --excellon-units mm --excellon-zeros-format decimal --excellon-oval-format alternate \
        --excellon-separate-th "$pcb"
    cp /tmp/fab/* /fab/
    cd /tmp/fab && python3 -m zipfile -c "/fab/${BASE}_jlcpcb.zip" *
    cd /tmp/p

    kicad-cli sch export pdf -o "/docs/${BASE}_schematic.pdf" "$sch"
    kicad-cli sch export bom -o "/docs/${BASE}_bom.csv" \
        --fields "Reference,Value,Spec,MPN,Footprint,\${QUANTITY}" \
        --labels "References,Value,Spec,MPN,Footprint,Qty" \
        --group-by "Value,Spec,Footprint" --sort-field Reference --exclude-dnp "$sch"
    kicad-cli pcb export pos --format csv --units mm --side both --exclude-dnp \
        -o "/tmp/${BASE}_pos.csv" "$pcb"
    python3 /tools/gen_jlcpcb_pcba.py \
        "/docs/${BASE}_bom.csv" \
        "/tmp/${BASE}_pos.csv" \
        "/fab/${BASE}_jlcpcb_bom.csv" \
        "/fab/${BASE}_jlcpcb_cpl.csv"
    for side in top bottom; do
        WEACT_3DMODEL_DIR=/tmp/p/WeAct_lib/WeAct.3dshapes kicad-cli pcb render --side $side \
            --width 1600 --height 1200 --quality high --background opaque \
            -o "/docs/${BASE}_pcb_${side}.png" "$pcb" >/dev/null
    done
    '
fi
ls -l "$kicad/gerbers" "$kicad/docs"
