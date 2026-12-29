"""Positive checks for external and local constant reflection and typed catches."""
import hashlib
import json

from verify import FIELDS, HERE, IMAGE, INPUTS, digest, inventory, rejection_oracle, run


LOADS = "a44a7322d53e1400c21e59aaba578f04836d2b11125dbea3c746a1d92cfb456f"
IMAGES = {"reflection": ("LiteralAccess", IMAGE), "loads": ("LiteralLoads", LOADS)}


def lines(rows):
    return ("\n".join(rows) + "\n").encode("ascii")


STORAGE = {
    "address": ("LiteralAddresses", "c982c3b7cff0a40c42695a0382b738f2d9cc85b992218c594f12419e9934192a"),
    "store": ("LiteralStores", "fb102aca6231346ff22a52b192ac0e436994477b67091e75108a236a85a2f12b"),
}
ALL_IMAGES = {**IMAGES, **STORAGE}


def plan(kind, rows):
    """Construct expected host input, stdout and trace independently of the host."""
    owner, _ = ALL_IMAGES[kind]
    cases, passed, sites, trace = [], [], [], []
    if kind == "reflection":
        # Also require the original uncaught .NET exceptions in this image.
        rejection_oracle(rows)
        if int(rows[-2].split("\t")[3]) != 73:
            raise ValueError("LocalValue changed")
    elif len(rows) != 46:
        raise ValueError("incomplete catch reference")
    for index, row in enumerate(rows):
        name, token, body, *values = row.split("\t")
        if kind == "reflection" and name.startswith("F"):
            continue
        entry = f"{owner}::{name}"
        if kind in ("loads", "address", "store"):
            load = 0x06000001 + 2 * index
            expected = b"\x02\x28" + load.to_bytes(4, "little") + bytes.fromhex("26160ADE0526170ADE000602612A")
            if (name != f"F{index:02d}" or token != f"{load + 1:08X}" or bytes.fromhex(body) != expected
                    or values != [str(1 ^ x) for x in INPUTS]):
                raise ValueError(f"incorrect protected call or catch result for {name}")
            opcode = {"loads": "7E", "address": "7F", "store": "80"}[kind]
            offset = "0001" if kind == "store" else "0000"
            calls = [f"{entry}\tIL_0001\t28\t{load:08X}\t{entry}\t{token}",
                     f"{owner}::Load{index:02d}\tIL_{offset}\t{opcode}\t{0x0A000004 + index:08X}\t{entry}\t{load:08X}"]
        elif name == "Control":
            if body != "7E3200000A14FE0102612A":
                raise ValueError("incorrect control")
            calls = [f"{entry}\tIL_0000\t7E\t0A000032\t{entry}\t{token}"]
        else:
            calls = [f"{entry}\tIL_{il:04X}\t{opcode}\t{target:08X}\t{entry}\t{token}"
                     for il, opcode, target in ((5, "28", 0x0A000001), (15, "6F", 0x0A000002),
                                                (20, "6F", 0x0A000003))]
        sites.extend(calls)
        trace.extend(calls * len(INPUTS))
        cases.append("\t".join([owner, name, *values]))
        passed.append(f"PASS {entry} 5")
    passed.append(f"NovaCLR priority methods={len(cases)} rows={len(cases) * len(INPUTS)} exceptions=0")
    return lines(cases), lines(sites), passed, trace


ORACLES = {
    "reflection": "ff0f59b5863fef5c074761ef56d09f26b3c70457fca9dfeed11c747df87a700a",
    "loads": "48d03e9678b818e08454134508016353f56afdf6877bee6902bdf032432fac73",
}


def expected(directory, kind):
    owner, image = ALL_IMAGES[kind]
    if digest(directory / (owner + ".dll")) != image or (directory / "oracle.err").read_bytes():
        raise ValueError(f"changed {kind} image or reference diagnostics")
    data = (directory / "oracle.out").read_text(encoding="ascii")
    if hashlib.sha256(data.encode("ascii")).hexdigest() != ORACLES["loads" if kind in STORAGE else kind]:
        raise ValueError(f"changed {kind} reference")
    return plan(kind, data.splitlines())


def inspect(directory, kind):
    cases, sites, outputs, trace = expected(directory, kind)
    if (directory / "cases.tsv").read_bytes() != cases or (directory / "sites.tsv").read_bytes() != sites:
        raise ValueError(f"unexpected {kind} host input or sites")
    for label in ("native", "plain"):
        if ((directory / (label + ".out")).read_text(encoding="ascii").splitlines() != outputs or
                (directory / (label + ".err")).read_bytes()):
            raise ValueError(f"{kind} {label} outputs differ from reference")
    if (directory / "raw.tsv").read_text(encoding="ascii").splitlines() != trace:
        raise ValueError(f"wrong {kind} invocation sequence")
    names = (ALL_IMAGES[kind][0] + ".dll", "oracle.out", "oracle.err", "cases.tsv", "sites.tsv",
             "native.out", "native.err", "plain.out", "plain.err", "raw.tsv")
    return {"entries": len(outputs) - 1, "rows": 5 * (len(outputs) - 1), "raw": len(trace),
            "files": {name: digest(directory / name) for name in names}}


def summary(directory, hosts):
    if set(hosts) != {"native", "plain"} or len(set(hosts.values())) != 2:
        raise ValueError("distinct tracing and plain hosts required")
    return {"runtime": "10.0.14", "hosts": hosts, "fields_sha256_lf": FIELDS, "fields": 46,
            "raw_values": 230, "local_raw": 5, "control": 5, "caught_missing_field": 230,
            "images": {kind: inspect(directory / kind, kind) for kind in IMAGES}}


def verify(args, storage=False):
    inventory(args.inventory)
    hosts = {"native": args.native.resolve(strict=True), "plain": args.plain.resolve(strict=True)}
    hashes = {label: digest(host) for label, host in hosts.items()}
    if len(set(hashes.values())) != 2:
        raise ValueError("distinct tracing and plain hosts required")
    out = args.output.resolve()
    out.mkdir(parents=True)
    run(out, "build", "dotnet", "build", HERE / "Generator.csproj", "-c", "Release",
        "--artifacts-path", out, "-m:1", "-p:NuGetAudit=false")
    for kind, (owner, _) in (STORAGE if storage else IMAGES).items():
        directory = out / kind
        directory.mkdir()
        flags = ["--" + kind] if storage else (["--caught"] if kind == "loads" else [])
        run(directory, "oracle", "dotnet", "--fx-version", "10.0.14",
            out / "bin/Generator/release/Generator.dll", HERE / "fields.tsv", *flags)
        cases, sites, outputs, _ = expected(directory, kind)
        (directory / "cases.tsv").write_bytes(cases)
        (directory / "sites.tsv").write_bytes(sites)
        for label, host in hosts.items():
            trace = ["raw.tsv"] if label == "native" else []
            run(directory, label, host, owner + ".dll", "cases.tsv", *trace)
            if digest(host) != hashes[label] or (directory / "cases.tsv").read_bytes() != cases:
                raise ValueError(f"changed {label} host or {kind} inputs")
            expected(directory, kind)
        inspect(directory, kind)
        print(kind, outputs[-1])
    if storage:
        report = {"runtime": "10.0.14", "hosts": hashes, "fields_sha256_lf": FIELDS,
                  "fields": 46, "caught_address": 230, "caught_store": 230, "direct_credit": 0,
                  "images": {kind: inspect(out / kind, kind) for kind in STORAGE}}
        (out / "summary.json").write_bytes((json.dumps(report, indent=2) + "\n").encode("ascii"))
        print("Both hosts caught 230 missing field addresses and 230 missing field stores.")
        return
    report = summary(out, hashes)
    (out / "summary.json").write_bytes((json.dumps(report, indent=2) + "\n").encode("ascii"))
    print("Both hosts: 230 external constants, 5 local values, 5 controls, 230 caught MissingFieldException.")
