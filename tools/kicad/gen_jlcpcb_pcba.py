#!/usr/bin/env python3
"""Convert KiCad BOM CSV + Position CSV into JLCPCB PCBA BOM and CPL files.

Outputs:
  - <out_dir>/<base>_jlcpcb_bom.csv  (Comment,Designator,Footprint,LCSC Part #)
  - <out_dir>/<base>_jlcpcb_cpl.csv  (Designator,Val,Package,Mid X,Mid Y,Rotation,Layer)

Design choices for JLCPCB compatibility:
  - Excludes non-assembled plug-in modules (U2 WeAct STM32G431 CoreBoard Long).
  - Expands KiCad hyphenated designator ranges (e.g. D1-D4 -> D1,D2,D3,D4).
  - Normalizes CPL rotations to [0, 360) deg and Layer to Top/Bottom.
  - Populates LCSC Part # only for verified exact-MPN matches; leaves others
    blank for live JLCPCB BOM matching or Global Sourcing (e.g. U3, U1).
  - Verifies exact 1:1 Designator parity between BOM and CPL.
"""

import csv
import re
import sys
from pathlib import Path

# Plug-in modules / non-PCBA parts excluded from JLCPCB assembly
EXCLUDE_REFS = {"U2"}

# Verified exact-MPN LCSC part numbers (left blank where generic or Global Sourcing)
VERIFIED_LCSC_BY_MPN = {
    "B6B-XH-A": "C144397",
    "B2B-XH-A": "C158012",
    "Bourns 3296W-1-102LF": "C57089",
    "Bourns 3296W-1-103LF": "C34846",
}
VERIFIED_LCSC_BY_VAL = {
    "2N7000": "C9114",
}


def expand_refs(refs_str: str) -> list[str]:
    out: list[str] = []
    for tok in refs_str.split(","):
        tok = tok.strip()
        if not tok:
            continue
        m = re.match(r"^([A-Za-z_]+)(\d+)-([A-Za-z_]*)(\d+)$", tok)
        if m:
            pfx, start_n, end_pfx, end_n = m.group(1), int(m.group(2)), m.group(3), int(m.group(4))
            if not end_pfx or end_pfx == pfx:
                for n in range(start_n, end_n + 1):
                    out.append(f"{pfx}{n}")
                continue
        out.append(tok)
    return out


def strip_lib_prefix(fp: str) -> str:
    return fp.split(":", 1)[1] if ":" in fp else fp


def make_comment(val: str, spec: str, mpn: str) -> str:
    val = val.strip()
    spec = spec.strip()
    mpn = mpn.strip()
    if mpn and mpn.lower() != val.lower():
        if val and val.lower() not in mpn.lower():
            return f"{mpn} ({val})"
        return mpn
    if val in ("TX", "DCD", "RX", "ERROR", "BT") and spec:
        # Include LED color so JLCPCB BOM matching distinguishes red/yellow/green/blue
        m = re.search(r"LED 5 mm,\s*([a-z]+(?:\s+or\s+[a-z]+)?)", spec, re.I)
        if m:
            return f"LED 5mm {m.group(1)} ({val})"
    if spec:
        # Keep concise electrical rating for passives (e.g. X7R/C0G/electrolytic/film)
        if "film PET" in spec:
            return f"{val} film PET 50V"
        if "C0G/NP0" in spec:
            return f"{val} 50V C0G/NP0"
        if "X7R" in spec:
            return f"{val} 50V X7R"
        if "aluminium electrolytic" in spec:
            return f"{val} 16V electrolytic"
        if "metal film, 0.25 W" in spec:
            return f"{val} 0.25W 1%"
        if "Pin header 1x2" in spec:
            return "PinHeader 1x2 2.54mm"
    return val or mpn or spec


def main() -> int:
    if len(sys.argv) != 5:
        print(f"Usage: {sys.argv[0]} <kicad_bom.csv> <kicad_pos.csv> <out_jlcpcb_bom.csv> <out_jlcpcb_cpl.csv>", file=sys.stderr)
        return 2

    in_bom, in_pos, out_bom, out_cpl = [Path(a) for a in sys.argv[1:5]]

    # 1. Build JLCPCB PCBA BOM
    bom_rows = []
    bom_refs: set[str] = set()
    with in_bom.open("r", encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            refs = [r for r in expand_refs(row["References"]) if r not in EXCLUDE_REFS]
            if not refs:
                continue
            val = row.get("Value", "").strip()
            spec = row.get("Spec", "").strip()
            mpn = row.get("MPN", "").strip()
            fp = strip_lib_prefix(row.get("Footprint", "").strip())
            comment = make_comment(val, spec, mpn)
            lcsc = VERIFIED_LCSC_BY_MPN.get(mpn) or VERIFIED_LCSC_BY_VAL.get(val) or ""
            bom_rows.append({
                "Comment": comment,
                "Designator": ",".join(refs),
                "Footprint": fp,
                "LCSC Part #": lcsc,
            })
            bom_refs.update(refs)

    # 2. Build JLCPCB PCBA CPL
    cpl_rows = []
    cpl_refs: set[str] = set()
    with in_pos.open("r", encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            ref = row["Ref"].strip()
            if ref in EXCLUDE_REFS or ref.startswith("REF"):
                continue
            x_mm = float(row["PosX"])
            y_mm = float(row["PosY"])
            rot = float(row["Rot"]) % 360.0
            if abs(rot - 360.0) < 1e-6:
                rot = 0.0
            side_raw = row["Side"].strip().lower()
            layer = "Top" if side_raw in ("top", "front", "f.cu") else "Bottom"
            cpl_rows.append({
                "Designator": ref,
                "Val": row["Val"].strip(),
                "Package": row["Package"].strip(),
                "Mid X": f"{x_mm:.4f}mm",
                "Mid Y": f"{y_mm:.4f}mm",
                "Rotation": f"{rot:.2f}",
                "Layer": layer,
            })
            cpl_refs.add(ref)

    if bom_refs != cpl_refs:
        only_bom = sorted(bom_refs - cpl_refs)
        only_cpl = sorted(cpl_refs - bom_refs)
        raise SystemExit(f"PCBA BOM/CPL mismatch! only_in_bom={only_bom}, only_in_cpl={only_cpl}")

    with out_bom.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["Comment", "Designator", "Footprint", "LCSC Part #"])
        w.writeheader()
        w.writerows(bom_rows)

    with out_cpl.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["Designator", "Val", "Package", "Mid X", "Mid Y", "Rotation", "Layer"])
        w.writeheader()
        w.writerows(cpl_rows)

    print(f"Wrote JLCPCB PCBA files: {len(bom_rows)} BOM lines, {len(cpl_rows)} CPL placements (excluded: {sorted(EXCLUDE_REFS)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
