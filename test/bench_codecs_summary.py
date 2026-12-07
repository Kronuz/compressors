"""Medians and spreads per row from bench_codecs_ab.sh logs: old against new, strata's rows first.

    python3 test/bench_codecs_summary.py LOG [LOG ...]

Each row's compress and decompress MB/s is the median over the rounds, with its min..max; the
change is new's median over old's, and "overlap" marks rows whose old and new ranges overlap.
"""

from __future__ import annotations

import statistics
import sys
from collections import defaultdict

Key = tuple[str, str, str]

# strata's rows first: 4 KiB LZ4 blocks, 64 KiB zstd at its flush and merge levels.
STRATA: list[tuple[str, str]] = [("lz4-block", "1"), ("zstd", "3"), ("zstd", "1")]


def read(paths: list[str]) -> dict[str, dict[Key, list[tuple[float, float, float]]]]:
    rows: dict[str, dict[Key, list[tuple[float, float, float]]]] = {
        "old": defaultdict(list),
        "new": defaultdict(list),
    }
    for path in paths:
        with open(path) as f:
            for line in f:
                parts = line.rstrip("\n").split("\t")
                if len(parts) != 7 or parts[0] not in rows or parts[1] == "codec":
                    continue
                side, codec, level, block, ratio, comp, dec = parts
                rows[side][(codec, level, block)].append(
                    (float(ratio), float(comp), float(dec))
                )
    return rows


def spread(values: list[float]) -> str:
    return f"{statistics.median(values):.1f} ({min(values):.1f}..{max(values):.1f})"


def main() -> None:
    rows = read(sys.argv[1:])
    print(
        "codec\tlevel\tblock\tn\tratio old\tratio new\tcompress old\tcompress new\tchange\tdecompress old\tdecompress new\tchange"
    )
    first = {row: i for i, row in enumerate(STRATA)}
    keys = sorted(rows["old"], key=lambda k: first.get((k[0], k[1]), len(STRATA)))
    for key in keys:
        old = rows["old"][key]
        new = rows["new"].get(key, [])
        if not new:
            continue
        cells = [*key, f"{len(old)}/{len(new)}", f"{old[0][0]:.4f}", f"{new[0][0]:.4f}"]
        for i in (1, 2):
            o = [r[i] for r in old]
            n = [r[i] for r in new]
            change = statistics.median(n) / statistics.median(o) - 1
            overlap = " overlap" if max(o) >= min(n) and max(n) >= min(o) else ""
            cells += [spread(o), spread(n), f"{change:+.1%}{overlap}"]
        print("\t".join(cells))


if __name__ == "__main__":
    main()
