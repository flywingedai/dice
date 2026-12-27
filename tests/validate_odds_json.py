#!/usr/bin/env python3
"""Parse dice odds JSON for strict syntax and expected shape (test-only)."""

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


def require_finite_percent(value: Any, label: str) -> None:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise ValueError(f"{label} must be a JSON number")
    if not math.isfinite(float(value)):
        raise ValueError(f"{label} must be finite")


def require_int_number(value: Any, label: str) -> int:
    if isinstance(value, bool) or not isinstance(value, int):
        raise ValueError(f"{label} must be a JSON integer")
    return value


def validate_int_outcomes(doc: Any) -> None:
    outcomes = doc["outcomes"]
    if not isinstance(outcomes, list) or len(outcomes) < 1:
        raise ValueError("outcomes must be a non-empty list")

    total = require_int_number(doc["total"], "total")
    mass = 0
    for index, outcome in enumerate(outcomes):
        if not isinstance(outcome, dict):
            raise ValueError("outcome must be an object")
        for key in ("value", "weight", "percent"):
            if key not in outcome:
                raise ValueError(f"outcome {index} missing {key}")
        require_int_number(outcome["value"], f"outcomes[{index}].value")
        weight = require_int_number(outcome["weight"], f"outcomes[{index}].weight")
        require_finite_percent(outcome["percent"], f"outcomes[{index}].percent")
        mass += weight

    if mass != total:
        raise ValueError("outcome weights must sum to total")


def validate_float_outcomes(doc: Any) -> None:
    outcomes = doc["outcomes"]
    if not isinstance(outcomes, list) or len(outcomes) < 1:
        raise ValueError("outcomes must be a non-empty list")

    total = require_int_number(doc["total"], "total")
    if total != 100:
        raise ValueError("float odds total must be 100")

    for index, outcome in enumerate(outcomes):
        if not isinstance(outcome, dict):
            raise ValueError("outcome must be an object")
        if "weight" in outcome:
            raise ValueError("float odds outcomes must not include weight")
        for key in ("value", "percent"):
            if key not in outcome:
                raise ValueError(f"outcome {index} missing {key}")
        require_int_number(outcome["value"], f"outcomes[{index}].value")
        require_finite_percent(outcome["percent"], f"outcomes[{index}].percent")


def validate_odds_doc(
    doc: Any,
    *,
    mode: str,
    expression: str,
    complete: bool,
    float_mode: bool,
) -> None:
    if not isinstance(doc, dict):
        raise ValueError("root must be an object")

    for key in ("mode", "expression", "complete", "total", "outcomes"):
        if key not in doc:
            raise ValueError(f"missing key: {key}")

    if doc["mode"] != mode or doc["expression"] != expression:
        raise ValueError("unexpected odds metadata")
    if doc["complete"] is not complete:
        raise ValueError("unexpected complete flag")

    if float_mode:
        validate_float_outcomes(doc)
    else:
        validate_int_outcomes(doc)


def run_odds(dice: str, config_home: Path, expression: str) -> str:
    env = os.environ.copy()
    env["XDG_CONFIG_HOME"] = str(config_home)
    out = subprocess.check_output([dice, "odds", expression], text=True, env=env)
    return out


def write_mode(config_home: Path, mode: str) -> str:
    mode_dir = config_home / "dice"
    mode_dir.mkdir(parents=True, exist_ok=True)
    mode_file = mode_dir / "mode"
    mode_file.write_text(mode + "\n", encoding="utf-8")
    return mode_file.read_text(encoding="utf-8")


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: validate_odds_json.py <dice-binary>", file=sys.stderr)
        return 2

    dice = sys.argv[1]

    try:
        with tempfile.TemporaryDirectory(prefix="dice-odds-json-") as tmp:
            config_home = Path(tmp)

            before_int = write_mode(config_home, "int")
            raw_2d6 = run_odds(dice, config_home, "2d6")
            doc_2d6 = strict_parse(raw_2d6)
            validate_odds_doc(
                doc_2d6,
                mode="int",
                expression="2d6",
                complete=True,
                float_mode=False,
            )
            if (config_home / "dice" / "mode").read_text(encoding="utf-8") != before_int:
                raise ValueError("odds int run mutated mode config")

            before_huge = write_mode(config_home, "int")
            raw_huge = run_odds(dice, config_home, "100(4d6>=14)")
            doc_huge = strict_parse(raw_huge)
            validate_odds_doc(
                doc_huge,
                mode="int",
                expression="100(4d6>=14)",
                complete=True,
                float_mode=False,
            )
            if (config_home / "dice" / "mode").read_text(encoding="utf-8") != before_huge:
                raise ValueError("huge int odds mutated mode config")

            before_float = write_mode(config_home, "float")
            raw_1d6 = run_odds(dice, config_home, "1d6")
            doc_1d6 = strict_parse(raw_1d6)
            validate_odds_doc(
                doc_1d6,
                mode="float",
                expression="1d6",
                complete=True,
                float_mode=True,
            )
            if (config_home / "dice" / "mode").read_text(encoding="utf-8") != before_float:
                raise ValueError("odds float run mutated mode config")

    except subprocess.CalledProcessError as exc:
        print(f"dice odds failed: {exc}", file=sys.stderr)
        return 1
    except (json.JSONDecodeError, ValueError) as exc:
        print(f"odds JSON validation failed: {exc}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())