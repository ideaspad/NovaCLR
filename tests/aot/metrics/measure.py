"""BM-401 scalar diagnostic. Run 7 shuffled groups, or replay a saved raw log."""

import argparse
import datetime
import hashlib
import os
import platform
import random
import subprocess
from pathlib import Path
from statistics import median

ROUTES = {"III": 0, "AAA": 7, "AIA": 5, "IAI": 2, "missing": 5}
OPS = 65536
CHECKSUM = sum(i * 3 // 2 + 1 for i in range(OPS))


def schedule():
    rng = random.Random(37)
    for group in range(1, 8):
        routes = list(ROUTES)
        rng.shuffle(routes)
        for route in routes:
            yield group, route


def parse(route, lines):
    trace = next(lines).split()
    fallback = int(route == "missing")
    if trace != ["trace", route, "3", str(ROUTES[route]), "2", str(fallback)]:
        raise ValueError(f"wrong actual path for {route}: {trace}")
    samples = []
    for _ in range(16):
        label, elapsed, checksum = next(lines).split()
        if label != "sample" or int(elapsed) <= 0 or int(checksum) != CHECKSUM:
            raise ValueError(f"invalid sample for {route}")
        samples.append(int(elapsed))
    return samples[5:]


def summarize(path):
    lines = iter(path.read_text(encoding="utf-8").splitlines())
    for label in ("BM401-v1", "host", "environment", "exe", "dll", "collector"):
        if next(lines).split()[0] != label:
            raise ValueError("invalid header")
    values = {name: [] for name in ROUTES}
    shortest = {name: float("inf") for name in ROUTES}
    for group, route in schedule():
        if next(lines) != f"group {group} {route}":
            raise ValueError("wrong process order")
        samples = parse(route, lines)
        values[route].append(median(samples) / OPS)
        shortest[route] = min(shortest[route], min(samples))
    if next(lines, None) is not None:
        raise ValueError("extra samples")
    print("route ns/Top rMAD% min_ms paired_delta_ns paired_ratio AOT/entries fallback/requests noise")
    for name, times in values.items():
        center = median(times)
        mad = median(abs(x - center) for x in times) / center
        deltas = [x - ref for x, ref in zip(times, values["III"])]
        ratios = [x / ref for x, ref in zip(times, values["III"])]
        hits = ROUTES[name].bit_count()
        missing = int(name == "missing")
        requested = hits + missing
        quality = "REMEASURE" if mad > .05 or shortest[name] < 1_000_000 else "screened"
        print(f"{name} {center:.3f} {mad * 100:.2f} {shortest[name] / 1e6:.3f} "
              f"{median(deltas):+.3f} {median(ratios):.4f} {hits}/3 "
              f"{f'{missing}/{requested}' if requested else 'n/a'} {quality}")
        print("  paired ratios", " ".join(f"{r:.4f}" for r in ratios))


def collect(args):
    if not args.exe or not args.dll or not args.host or not args.host.strip():
        raise ValueError("supply --exe, --dll and anonymous --host")
    with args.log.open("x", encoding="utf-8") as stream:
        print("BM401-v1", datetime.datetime.now(datetime.timezone.utc).isoformat(), file=stream)
        print("host", args.host, file=stream)
        print("environment", platform.platform(), platform.processor(), os.cpu_count(), file=stream)
        for key, path in [("exe", args.exe), ("dll", args.dll), ("collector", Path(__file__))]:
            print(key, hashlib.sha256(path.read_bytes()).hexdigest(), file=stream)
        for group, route in schedule():
            print("group", group, route, file=stream, flush=True)
            result = subprocess.run([args.exe.resolve(), args.dll.resolve(), route], timeout=90,
                                    stdout=subprocess.PIPE, text=True, encoding="ascii", check=True)
            print(result.stdout, end="", file=stream, flush=True)
            parse(route, iter(result.stdout.splitlines()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--replay", action="store_true")
    parser.add_argument("--exe", type=Path)
    parser.add_argument("--dll", type=Path)
    parser.add_argument("--host")
    args = parser.parse_args()
    if not args.replay:
        collect(args)
    summarize(args.log)


if __name__ == "__main__":
    main()
