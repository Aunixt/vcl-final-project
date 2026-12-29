"""Compare a fresh D5 CSV export with the published run on the same toolchain."""

import argparse
import csv
import sys
from pathlib import Path

BASELINE = Path(__file__).resolve().parents[1] / "docs" / "validation"
TABLES = (
    ("phase3.csv", "phase3.csv"),
    ("phase4/compression.csv", "phase4/compression.csv"),
    ("phase4/sections.csv", "phase4/sections.csv"),
    ("phase4/budgets.csv", "phase4/budgets.csv"),
    ("phase6/loads.csv", "loads.csv"),
    ("phase7/trials.csv", "trials.csv"),
    ("phase7/beam-impact.csv", "beam-impact.csv"),
)


def read(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.reader(stream))


def compare(reference, export, tolerance):
    expected, actual = read(reference), read(export)
    if len(expected) != len(actual) or not actual or expected[0] != actual[0]:
        raise ValueError(f"{export}: column names or row count changed")
    columns = expected[0]
    # The reference files store runtimes as well as physical quantities.
    indices = [i for i, name in enumerate(columns) if not name.endswith("_ms")]
    largest = 0.0
    for line, (old, new) in enumerate(zip(expected[1:], actual[1:]), start=2):
        if len(old) != len(columns) or len(new) != len(columns):
            raise ValueError(f"{export}:{line}: incomplete record")
        for i in indices:
            if old[i] == new[i]:
                continue
            if tolerance:
                try:
                    difference = abs(float(old[i]) - float(new[i]))
                except ValueError:
                    difference = float("inf")
                if difference <= tolerance:
                    largest = max(largest, difference)
                    continue
            raise ValueError(f"{export}:{line}: {columns[i]} expected {old[i]}, got {new[i]}")
    return len(actual) - 1, largest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path)
    parser.add_argument("--previous", type=Path, help="Require exact non-timing fields against another export")
    args = parser.parse_args()
    failed = False
    for baseline, name in TABLES:
        reference = args.previous / name if args.previous else BASELINE / baseline
        # Archived stage 3/4 tables differ from a rerun of 3e1d7bd by less than 1e-13.
        tolerance = 1e-12 if not args.previous and baseline.startswith(("phase3", "phase4")) else 0
        try:
            count, delta = compare(reference, args.export / name, tolerance)
            print(f"PASS  {name} ({count} rows, max difference {delta:.3g})")
        except (OSError, ValueError, csv.Error) as error:
            print(f"FAIL  {error}", file=sys.stderr)
            failed = True
    sys.exit(int(failed))
