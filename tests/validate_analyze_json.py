#!/usr/bin/env python3
"""Parse dice analyze JSON for strict syntax and expected shape (test-only)."""

from __future__ import annotations

import json
import math
import os
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any


def strict_parse(raw: str) -> Any:
    def reject_constant(text: str) -> None:
        raise json.JSONDecodeError(f"forbidden JSON constant {text!r}", raw, 0)

    return json.loads(raw, parse_constant=reject_constant)


def require_finite_number(value: Any, label: str) -> None:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{label} must be a JSON number")
    if not math.isfinite(float(value)):
        raise ValueError(f"{label} must be finite")


def validate_analyze_doc(doc: Any, *, mode: str, expression: str) -> None:
    if not isinstance(doc, dict):
        raise ValueError("root must be an object")

    required = ("mode", "expression", "complete", "mean", "median", "stddev", "bands")
    for key in required:
        if key not in doc:
            raise ValueError(f"missing key: {key}")

    if doc["mode"] != mode or doc["expression"] != expression:
        raise ValueError("unexpected analyze metadata")
    if doc["complete"] is not True:
        raise ValueError("expected complete analyze output")

    require_finite_number(doc["mean"], "mean")
    require_finite_number(doc["median"], "median")
    require_finite_number(doc["stddev"], "stddev")

    bands = doc["bands"]
    if not isinstance(bands, list) or len(bands) < 1:
        raise ValueError("bands must be a non-empty list")

    for index, band in enumerate(bands):
        if not isinstance(band, dict):
            raise ValueError("band must be an object")
        for key in ("sd", "low", "high", "percent"):
            if key not in band:
                raise ValueError(f"band {index} missing {key}")
            require_finite_number(band[key], f"bands[{index}].{key}")


def run_analyze(dice: str, config_home: Path, *extra_args: str) -> str:
    env = os.environ.copy()
    env["XDG_CONFIG_HOME"] = str(config_home)
    out = subprocess.check_output(
        [dice, "analyze", "2d6", *extra_args],
        text=True,
        env=env,
    )
    return out


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: validate_analyze_json.py <dice-binary>", file=sys.stderr)
        return 2

    dice = sys.argv[1]

    try:
        with tempfile.TemporaryDirectory(prefix="dice-analyze-json-") as tmp:
            config_home = Path(tmp)
            mode_dir = config_home / "dice"
            mode_dir.mkdir(parents=True)

            mode_file = mode_dir / "mode"
            mode_file.write_text("int\n", encoding="utf-8")
            before_int = mode_file.read_text(encoding="utf-8")

            raw_int = run_analyze(dice, config_home)
            doc_int = strict_parse(raw_int)
            validate_analyze_doc(doc_int, mode="int", expression="2d6")

            after_int = mode_file.read_text(encoding="utf-8")
            if after_int != before_int:
                raise ValueError("analyze mutated int mode config")

            mode_file.write_text("float\n", encoding="utf-8")
            before_float = mode_file.read_text(encoding="utf-8")

            raw_float = run_analyze(dice, config_home)
            doc_float = strict_parse(raw_float)
            validate_analyze_doc(doc_float, mode="float", expression="2d6")

            after_float = mode_file.read_text(encoding="utf-8")
            if after_float != before_float:
                raise ValueError("analyze mutated external float mode config")

    except subprocess.CalledProcessError as exc:
        print(f"dice analyze failed: {exc}", file=sys.stderr)
        return 1
    except (json.JSONDecodeError, ValueError) as exc:
        print(f"analyze JSON validation failed: {exc}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())