"""Compare the Y41 five-entry capture directly to the cumulative predicate build."""
import argparse
from dataclasses import replace
from pathlib import Path

from priority_half_helpers import children as half_children
from priority_replay import digest, require
from priority_wrapped_predicates import BASE, HALF_CONTROLS, Predicates, children, streams


def nested(site, visit):
    if site.key in HALF_CONTROLS:
        yield from half_children(replace(site, key=site.key.split(".")[1]), visit)
    else:
        yield from children(site, visit)


class Combined(Predicates):
    """Evaluate five-entry streams only. Helper controls require additional entries."""

    def __init__(self, facade):
        super().__init__(facade)
        self.children = nested
        self.controls = self.controls - HALF_CONTROLS

    def classify(self, table, counts):
        raise ValueError("a five-entry subset cannot establish both direct helper controls")


def compare(baseline, prefer, removed):
    for mode, expected in (("fixed", (70, 197, 11)), ("facade", (135, 857, 22))):
        batch = Combined(mode == "facade")
        paths = streams(baseline, mode)
        require(tuple(map(digest, paths)) == BASE, "wrong Y41 subset")
        left, prior = [path.read_bytes().splitlines(keepends=True) for path in paths]
        for phase, folder in (("prefer", prefer), ("removed", removed)):
            right, current = [path.read_bytes().splitlines(keepends=True) for path in streams(folder, mode)]
            visits = batch.compare(left, right, prior, current)
            delta = batch.changes(visits)
            roots = sum(int(row["direct"]) for row in delta)
            events = sum(int(row["events"]) for row in delta)
            require((roots, events, len(delta)) == expected and visits.total() == 135 and
                    len(current) - len(prior) == events, "wrong combined counts")
            print("PASS", mode, phase, roots, "roots", 135 - roots, "retained", events, "added", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("baseline", "prefer", "removed"):
        parser.add_argument("--" + name, type=Path, required=True)
    compare(**vars(parser.parse_args()))
