"""Replay the fixed Y45String -> Y46 transition from the repository root.

--input PRIOR --index PREVIOUS/declarations.csv --before OLD --after NEW --out FRESH
--verify DIR checks only the compact tables and their manifest. The extra NFloat
forwarding assembly is a separate regression and never changes this ledger.
"""
from collections import Counter
from contextlib import ExitStack
from hashlib import sha256

from priority_predicate_matrix import Matrix
from priority_replay import CORE_SHA, TABLES, check_capture, digest, require, run, signed


INDEX = "5357e69c9be2ead788e897c2b0c74d1c5f87e0a9278b366636c9820c29d98594"
AUDIT = "c859586d413fff3a6be5a5fb64db080233413ab40e770fbde6218203d467c17f"
MANAGED = "a5c74222e654ecf4cad315cedc56691a8858022afe5ddaa3cda684972ed12b8c"
AFTER = ("8815d140da2832ea6c9568ed358fe81d5f458f106b98eab8e92d123daba60469",
         "cd8de8af661f4369faf50e6e6424efe1a9ad87a2a08843c4205f5af280432077")
OUTPUTS = {
    "by-task.csv": "75e9bf3abb43bffe8580d512359c113edfa0497b8d1b2d1ea2dee5bb97d68240",
    "changes.csv": "d303cd9cbfc003739b43ca6416528e39f33cf6c3ec6e8dc4781d25377d54c4ad",
    "declarations.csv": "5fbae7c70dc8eb7c2e7d2f74a634d72739c7088b1eef9703e736de4e0554fb9b",
}
PRIOR = Counter({"enter": 604613, "return": 604259, "service": 288168, "unwind": 354, "throw": 182, "legacy": 83})
ADDED = Counter({"enter": 98, "return": 98, "service": 1})
PRIOR_CALLS = Counter({
    ("06001482", "enter"): 10, ("06001484", "enter"): 4, ("06002778", "enter"): 5,
    ("06002CFD", "enter"): 30, ("06007841", "service"): 30,
})
CORE = CORE_SHA.encode("ascii")
HELPER_CLASSES = {
    "06002778": ("System.UInt16", "PopCount", "ORIGINAL", ""),
    "06002CFD": ("System.Numerics.BitOperations", "PopCount", "ORIGINAL", ""),
    "06007841": ("System.Runtime.Intrinsics.X86.Popcnt", "IsSupported", "NATIVE", "RuntimeHelper/00000018"),
}


class Stream:
    """Hash each physical row in the same pass as the ordered tree comparison."""

    def __init__(self, source, managed=False, selected=()):
        self.source = iter(source)
        self.hash = sha256()
        self.rows = 0
        self.actions = Counter() if managed else None
        self.selected = {token.encode("ascii") for token in selected}
        self.calls = Counter()

    def __iter__(self):
        return self

    def __next__(self):
        row = next(self.source)
        self.hash.update(row)
        self.rows += 1
        if self.actions is not None:
            fields = row.rstrip(b"\r\n").split(b"\t")
            require(len(fields) in (8, 9), "wrong event width")
            action = "legacy" if len(fields) == 8 else fields[-1].decode("ascii")
            self.actions[action] += 1
            if fields[5] == CORE and fields[6] in self.selected and action in ("enter", "service"):
                self.calls[fields[6].decode("ascii"), action] += 1
        return row

    def finish(self, expected, rows):
        require(next(self, None) is None and self.rows == rows, "unconsumed or wrong row count")
        require(self.hash.hexdigest() == expected, "wrong raw capture digest")


class Classifiers(Matrix):
    def __init__(self):
        super().__init__(False)

    def compare(self, left, right, prior, current):
        counts = super().compare(left, right, prior, current)
        retained = sum(n for s, n in counts.items() if s.key in self.controls)
        require((len(counts), counts.total(), retained) == (135, 675, 605), "wrong predicate controls")
        edges = self.edges(counts)
        require(edges == Counter({
            ("0600152B", "IL_0002", "0600147E"): 5,
            ("0600147E", "IL_0001", "06001482"): 5,
            ("0600147E", "IL_0009", "06001482"): 4,
            ("060014D5", "IL_0001", "06000D53"): 5,
            ("060014D5", "IL_000F", "06001478"): 3,
            ("060014D5", "IL_0016", "06001479"): 3,
            ("060014D5", "IL_0020", "06002778"): 1,
            ("06002778", "IL_0001", "06002CFD"): 1,
            ("06002CFD", "IL_0012", "06002D14"): 1,
        }), "wrong nested Half edges")
        return counts

    def classify(self, table, counts):
        # These nested calls are already covered. A service is not an IL entry.
        found = set()
        for row in table:
            token = row["tokens"]
            if row["module"] == "System.Private.CoreLib" and token in HELPER_CLASSES:
                actual = row["type"], row["name"], row["after"], row["handler_ids"]
                require(token not in found and actual == HELPER_CLASSES[token], "wrong prior helper")
                found.add(token)
        require(found == HELPER_CLASSES.keys(), "missing prior helper")
        changes, tasks = super().classify(table, counts)
        require(len(changes) == 13 and sum(int(r["events"]) for r in changes) == ADDED.total(),
                "wrong changes")
        return changes, tasks

    def check_calls(self, counts, old, now):
        require(old == PRIOR_CALLS, "wrong prior mixed/retained history")
        expected = old.copy()
        for site, n in counts.items():
            if site.key not in self.controls:
                expected[self.declarations[site.key]["tokens"], "enter"] += n
        for (_, _, token), n in self.edges(counts).items():
            if token in HELPER_CLASSES or ("System.Private.CoreLib", token) in self.identities:
                expected[token, "enter"] += n
        expected["06007841", "service"] += 1
        require(now == expected, "wrong original or service observations")

    def replay(self, inputs, before, after, audit, managed):
        require((audit, managed) == (AUDIT, MANAGED) and len(AFTER) == 2, "unsealed capture pair")
        for name, expected in signed.INPUTS.items():
            require(digest(inputs / name) == expected, "wrong Priority input " + name)
        check_capture(before)
        check_capture(after)
        selected = {row["tokens"] for row in self.declarations.values()} | set(HELPER_CLASSES)
        with ExitStack() as stack:
            streams = [Stream(stack.enter_context((folder / name).open("rb")), name == "managed.tsv", selected)
                       for name in ("audit.tsv", "managed.tsv") for folder in (before, after)]
            counts = self.compare(*streams)
            left, right, old, now = streams
            left.finish(AUDIT, 2912342)
            right.finish(AFTER[0], 2912342)
            old.finish(MANAGED, PRIOR.total())
            now.finish(AFTER[1], PRIOR.total() + ADDED.total())
            require(old.actions == PRIOR and now.actions == PRIOR + ADDED, "wrong execution totals")
            self.check_calls(counts, old.calls, now.calls)
            print("Observed before", old.calls, "observed after", now.calls)
        print("PASS 2912342 dispatch rows, 1497659 preserved events, 98 enters, 98 returns, 1 service")
        return counts

    def verify(self, folder, outputs):
        required = {*TABLES, "outputs.sha256"}
        seen = {path.name for path in folder.iterdir()}
        require(seen in (required, required - {"declarations.csv"}), "wrong archive files")
        require(all((folder / name).is_file() and not (folder / name).is_symlink() for name in seen),
                "non-regular archive file")
        super().verify(folder, outputs)


if __name__ == "__main__":
    require(len(AFTER) == 2, "unsealed capture pair")
    run(__doc__, Classifiers(), AUDIT, MANAGED, INDEX, OUTPUTS)
