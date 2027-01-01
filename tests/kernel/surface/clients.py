"""Windows x64 MSVC. Independent C11 and trace processes, same installed library.

Rows must be independent probes. A process owns each consecutive shard. Within
one shard calls reuse a catalog until a terminal failure. Logs retain the shard,
row, catalog ordinal and separate one-time/open/resolve/invoke costs. Runtimes
here include concurrent machine load and do not establish a performance claim.
"""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import time

HERE = Path(__file__).resolve().parent
FX = ("System.Private.CoreLib.dll", "System.Runtime.dll", "System.Collections.dll")
FIELDS = ("step id image token pc il entry backend cil operand op next symbol service "
          "target_image target_token closed target_closed icount ccount filters collections polls").split()
TEXT = {"backend", "op", "closed", "target_closed"}
LEDGER = ("icount", "ccount", "filters", "collections", "polls")
FAILURE = ("version size request_id context image method steps stage effects health disposition "
           "token il_offset file_offset").split()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def save(path, data):
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def digest(file):
    with file.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def invoke(work, label, command):
    with (work / f"{label}.log").open("xb") as out, (work / f"{label}.err").open("xb") as err:
        before = time.perf_counter_ns()
        process = subprocess.run(list(map(str, command)), cwd=work, stdout=out, stderr=err, timeout=600)
        elapsed = time.perf_counter_ns() - before
    save(work / f"{label}.process.json", dict(command=list(map(str, command)), wall_ns=elapsed,
                                             exit=process.returncode))
    require(process.returncode == 0, f"{label} exited {process.returncode}, see {work}")
    return elapsed


PROFILES = ("default", "r9-c2")


def compile_clients(work, source, install, config, profile="default"):
    require(profile in PROFILES, "unsupported profile")
    flags = ["/MDd", "/Od"] if config == "Debug" else ["/MD", "/O2", "/DNDEBUG"]
    profile_flags = ["/DNOVA_PROFILE_R9_C2"] if profile == "r9-c2" else []
    library = install / "lib/novaclr.lib"
    for name, filename, options in [
        ("host", "host.c", ["/TC", "/std:c11", *profile_flags]),
        ("trace", "trace.cpp", ["/EHsc", "/std:c++17", *profile_flags,
                                *(["/D_ITERATOR_DEBUG_LEVEL=0"] if config == "Debug" else []),
                                "/I", source / "src"]),
    ]:
        shutil.copyfile(HERE / filename, work / filename)
        invoke(work, "compile-" + name, [
            "cl.exe", "/nologo", "/utf-8", "/W4", "/WX", *flags, *options,
            "/I", install / "include", "/sourceDependencies", f"{name}.includes.json",
            filename, f"/Fe:{name}.exe", "/link", library, "bcrypt.lib",
        ])
        includes = json.loads((work / f"{name}.includes.json").read_text(encoding="utf-8-sig"))
        paths = list(map(Path, includes["Data"]["Includes"]))
        private = [p for p in paths if p.is_relative_to(source / "src")]
        require((install / "include/novaclr/api.h") in paths, "unexpected public header")
        if name == "host":
            require(not private, "C11 consumer used private headers")
        else:
            require(source / "src/runtime/call_driver.h" in private, "wrong observer headers")
            save(work / "private.json", {str(p.relative_to(source)): digest(p) for p in private})


def host_rows(path, offset, expected_images=None):
    sessions, rows = [], []
    active = None
    with path.open(encoding="utf-8") as stream:
        tag, hz, query = next(stream).split()
        require(tag == "query" and int(hz) > 0, "missing counter")
        for line in stream:
            tag, *fields = line.rstrip("\r\n").split("\t")
            if tag == "open":
                require(active is None and len(fields) >= 8, "nested catalog")
                nums = list(map(int, fields))
                context, images = nums[0], nums[1:-3]
                if expected_images is not None:
                    require(len(images) == expected_images, "unexpected framework image count")
                create, load, seal = nums[-3:]
                active = dict(context=context, images=images,
                              create_ticks=create, read_and_load_ticks=load, seal_ticks=seal,
                              first_row=offset + len(rows))
                sessions.append(active)
            elif tag == "close":
                context, close = map(int, fields)
                require(active and context == active["context"], "orphan close")
                active.update(close_ticks=close, past_last_row=offset + len(rows))
                active = None
            else:
                require(active and tag == "row", "orphan result")
                name = fields[0]
                arg, context, method, resolve, call, status, result = map(int, fields[1:8])
                require(active["context"] == context, "stale result")
                failure = None
                if status:
                    failure = dict(zip(FAILURE, map(int, fields[8:-1]), strict=True))
                    failure.update(status=status, diagnostic=fields[-1])
                    image = failure["image"]
                    failure["image_index"] = active["images"].index(image) if image else None
                    require(failure["context"] == context and failure["request_id"], "invalid failure")
                    result = None
                rows.append(dict(method=name, argument=arg, status=status, result=result, failure=failure,
                                 session=len(sessions), method_handle=method, resolve_ticks=resolve,
                                 invoke_ticks=call))
    require(active is None, "missing catalog retirement")
    return rows, dict(clock_hz=int(hz), query_ticks=int(query), sessions=sessions)


def traces(path):
    session = 0
    events = []
    entered = 0
    with path.open(encoding="utf-8") as stream:
        for line in stream:
            line = line.rstrip("\r\n")
            if line == "open":
                require(not events, "orphan trace")
                session += 1
            elif line.startswith("@\t"):
                _, name, arg, status, result, token, steps, *metrics = line.split("\t")
                if not int(status):
                    require(len(events) == int(steps) and events, "truncated trace")
                    first = events[0]
                    require(first["entry"] and first["image"] == 0 and first["token"] == int(token),
                            "wrong trace root")
                    require([events[-1][key] for key in LEDGER] == list(map(int, metrics)),
                            "trace ledger mismatch")
                else:
                    require(not events, "rejected call attributed trace events")
                yield name, int(arg), int(status), int(result), session, events
                events, entered = [], 0
            else:
                event = {k: v if k in TEXT else int(v)
                         for k, v in zip(FIELDS, line.split(","), strict=True)}
                require(event["step"] == len(events) + 1 and event["entry"] in (0, 1),
                        "noncontiguous trace")
                entered += event["entry"]
                require(event["backend"] == "interp" and not event["ccount"] and event["icount"] == entered,
                        "unexpected execution backend or frame count")
                events.append(event)
    require(not events, "unterminated trace")


def process_shard(work, offset, rows, extra_fx=()):
    stem = f"{offset:06d}"
    requests = f"{stem}.tsv"
    (work / requests).write_text("".join(f"{name}\t{arg}\n" for name, arg in rows), encoding="utf-8")
    times = {kind: invoke(work, f"{stem}-{kind}", [work / f"{kind}.exe", requests, *extra_fx])
             for kind in ("host", "trace")}
    calls, costs = host_rows(work / f"{stem}-host.log", offset,
                             expected_images=1 + len(FX) + len(extra_fx))
    timings = []
    for i, (call, expected, event) in enumerate(zip(calls, rows, traces(work / f"{stem}-trace.log"),
                                                    strict=True), offset):
        name, arg, status, value, session, trace = event
        require((name, arg) == expected == (call["method"], call["argument"]), "request order drift")
        cost = {k: call.pop(k) for k in ("session", "method_handle", "resolve_ticks", "invoke_ticks")}
        timings.append(dict(row=i, **cost))
        parity = (session == cost["session"] and status == call["status"]
                  and (status != 0 or value == call["result"]))
        call.update(trace=trace, parity=parity)
    save(work / f"{stem}-timings.json", dict(offset=offset, wall_ns=times, calls=timings, **costs))
    return calls


def run(source: Path, install: Path, runtime: Path, app: Path, requests: Path, output: Path,
        config: str, *, jobs=4, batch_size=128, extra_fx=(), profile="default"):
    """Return request-ordered rows. A trace is from a separate replay, never the C11 process."""
    require(config in ("Debug", "Release") and profile in PROFILES and jobs > 0 and batch_size > 0, "bad settings")
    source, install, runtime, app, requests, output = (
        Path(p).resolve(strict=False) for p in (source, install, runtime, app, requests, output))
    output.mkdir(parents=True)
    rows = []
    for line in requests.read_text(encoding="utf-8-sig").splitlines():
        name, decimal = line.split("\t")
        require(re.fullmatch(r"[A-Za-z_][A-Za-z_0-9]{0,94}", name), "invalid method name")
        require(re.fullmatch(r"[+-]?[0-9]+", decimal), "invalid argument")
        value = int(decimal)
        require(-(1 << 31) <= value < 1 << 31, "argument out of range")
        rows.append((name, value))
    require(rows, "no requests")
    fx_list = tuple(FX) + tuple(extra_fx)
    require(len(set(fx_list)) == len(fx_list), "duplicate framework assembly")
    paths = {"Surface.dll": app, "requests.tsv": requests, **{file: runtime / file for file in fx_list}}
    for name, original in paths.items():
        shutil.copyfile(original, output / name)
    library = install / "lib/novaclr.lib"
    inputs = {name: output / name for name in paths}
    inputs.update(library=library, header=install / "include/novaclr/api.h")
    original = {name: digest(path) for name, path in inputs.items()}
    compile_clients(output, source, install, config, profile=profile)
    binaries = {file: digest(output / file) for file in ("host.exe", "trace.exe", "host.c", "trace.cpp")}
    meta = dict(sha256=original, clients=binaries, count=len(rows), jobs=jobs,
                batch_size=batch_size, config=config, source=str(source),
                install=str(install))
    if extra_fx:
        meta["framework"] = list(fx_list)
    if profile != "default":
        meta["profile"] = profile
    save(output / "inputs.json", meta)
    started = time.perf_counter_ns()
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(process_shard, output, i, rows[i:i + batch_size], extra_fx)
                   for i in range(0, len(rows), batch_size)]
        result = [row for future in futures for row in future.result()]
    require(original == {name: digest(path) for name, path in inputs.items()}, "input changed")
    summary = dict(rows=len(result), shards=len(futures), wall_ns=time.perf_counter_ns() - started,
                   parity=sum(row["parity"] for row in result),
                   success=sum(row["status"] == 0 for row in result))
    if profile != "default":
        summary["profile"] = profile
    save(output / "summary.json", summary)
    return result
