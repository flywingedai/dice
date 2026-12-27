#!/usr/bin/env python3
"""Parse dice analyze JSON for strict syntax and expected shape (test-only)."""

from __future__ import annotations

import json
import subprocess
import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: validate_analyze_json.py <dice-binary>", file=sys.stderr)
        return 2

    dice = sys.argv[1]
    try:
        raw = subprocess.check_output([dice, "analyze", "2d6"], text=True)
    except subprocess.CalledProcessError as exc:
        print(f"dice analyze failed: {exc}", file=sys.stderr)
        return 1

    try:
        doc = json.loads(raw)
    except json.JSONDecodeError as exc:
        print(f"invalid JSON: {exc}", file=sys.stderr)
        return 1

    required = ("mode", "expression", "complete", "mean", "median", "stddev", "bands")
    for key in required:
        if key not in doc:
            print(f"missing key: {key}", file=sys.stderr)
            return 1

    if doc["mode"] != "int" or doc["expression"] != "2d6" or doc["complete"] is not True:
        print("unexpected analyze metadata", file=sys.stderr)
        return 1

    bands = doc["bands"]
    if not isinstance(bands, list) or len(bands) < 1:
        print("bands must be a non-empty list", file=sys.stderr)
        return 1

    for band in bands:
        if not isinstance(band, dict):
            print("band must be an object", file=sys.stderr)
            return 1
        for key in ("sd", "low", "high", "percent"):
            if key not in band:
                print(f"band missing {key}", file=sys.stderr)
                return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())