#!/usr/bin/env python3
# Aura — Copyright (c) 2026 NX Audio. Proprietary, all rights reserved (see LICENSE).
"""Rebuilds the OPRA headphone-EQ snapshot embedded in Aura (Resources/opra/opra.json.gz).

Usage:
    git clone --depth 1 https://github.com/opra-project/OPRA /tmp/opra
    pip install jsonschema
    python3 tools/opra_snapshot.py /tmp/opra

Every vendor / product / EQ entry of dist/database_v1.jsonl is validated against OPRA's own schemas (schemas/*.json)
and its references are checked; any error stops the script and nothing is written. The output keeps only what Aura
shows or plays (names, type, author, details, link, preamp, bands), in a compact JSON, gzipped with a fixed timestamp
(the same input gives the same bytes). The OPRA commit and its date are recorded in it.

The data stays under CC BY-SA 4.0 (adapted by NextDSP: converted to a compact format); see Licences.txt.
"""
import gzip
import json
import pathlib
import subprocess
import sys

try:
    import jsonschema
except ImportError:
    sys.exit("jsonschema is needed: pip install jsonschema")

TYPES = {"peak_dip": "P", "low_shelf": "L", "high_shelf": "H", "low_pass": "LP", "high_pass": "HP", "band_pass": "BP", "band_stop": "BS"}
OUT = pathlib.Path(__file__).resolve().parent.parent / "Resources" / "opra" / "opra.json.gz"


def main(opra: pathlib.Path) -> None:
    schemas = {t: json.loads((opra / "schemas" / f"{t}_info.json").read_text(encoding="utf-8")) for t in ("vendor", "product", "eq")}
    validators = {t: jsonschema.Draft7Validator(s) for t, s in schemas.items()}
    vendors, products, eqs, errors = {}, {}, [], []
    with open(opra / "dist" / "database_v1.jsonl", encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            if not line.strip():
                continue
            o = json.loads(line)
            kind, ident, data = o.get("type"), o.get("id"), o.get("data")
            if kind not in validators or not isinstance(ident, str) or not ident:
                errors.append(f"line {n}: unknown entry {line[:80]!r}")
                continue
            for e in validators[kind].iter_errors(data):
                errors.append(f"line {n} ({ident}): {e.message}")
            {"vendor": vendors, "product": products}.get(kind, {})[ident] = data
            if kind == "eq":
                eqs.append((ident, data))
    for pid, p in products.items():
        if p.get("vendor_id") not in vendors:
            errors.append(f"product {pid}: unknown vendor {p.get('vendor_id')!r}")
    for eid, e in eqs:
        if e.get("product_id") not in products:
            errors.append(f"eq {eid}: unknown product {e.get('product_id')!r}")
        for b in e["parameters"]["bands"]:
            if not 0 < b["frequency"] <= 100000:
                errors.append(f"eq {eid}: frequency {b['frequency']} out of range")
    if errors:
        print("\n".join(errors[:50]), file=sys.stderr)
        sys.exit(f"{len(errors)} error(s): nothing written")

    vendor_ids, product_ids = list(vendors), list(products)
    vi, pi = {v: i for i, v in enumerate(vendor_ids)}, {p: i for i, p in enumerate(product_ids)}
    try:
        commit = subprocess.check_output(["git", "-C", str(opra), "log", "-1", "--format=%H %cI"], text=True).split()
    except (OSError, subprocess.CalledProcessError):
        commit = ["unknown", "unknown"]
    snapshot = {
        "meta": {"source": "https://github.com/opra-project/OPRA", "commit": commit[0], "date": commit[1],
                 "vendors": len(vendors), "products": len(products), "eqs": len(eqs)},
        "v": [vendors[v]["name"] for v in vendor_ids],
        "p": [[vi[products[p]["vendor_id"]], products[p]["name"], products[p]["subtype"]] for p in product_ids],
        # [product, id, author, details, link, preamp dB, [[type, Hz, dB, Q or slope], ...]]
        "e": [[pi[e["product_id"]], eid, e["author"], e.get("details", ""), e.get("link", ""), e["parameters"]["gain_db"],
               [[TYPES[b["type"]], b["frequency"], b.get("gain_db", 0), b.get("slope", 12) if b["type"] in ("low_pass", "high_pass") else b["q"]]
                for b in e["parameters"]["bands"]]] for eid, e in eqs],
    }
    raw = json.dumps(snapshot, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_bytes(gzip.compress(raw, 9, mtime=0))
    print(f"{OUT}: {len(vendors)} vendors, {len(products)} products, {len(eqs)} EQ, {OUT.stat().st_size} bytes (OPRA {commit[0][:7]}, {commit[1]})")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(pathlib.Path(sys.argv[1]))
