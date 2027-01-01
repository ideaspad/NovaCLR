"""Credit direct physical execution only when independently witnessed in observer replay."""
from collections import Counter, defaultdict
import csv
import hashlib
import json
from pathlib import Path

import clients
from clients import digest, require, save


def table(file, header, rows):
    with file.open("x", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=header)
        writer.writeheader()
        writer.writerows(rows)


def entry(group, trace, fx=clients.FX):
    """A metadata reference, a service or a projected constant alone earns no body credit."""
    token = group["wrapper"]["token"]
    require(trace and trace[0]["token"] == token and trace[0]["image"] == 0 and trace[0]["entry"],
            "wrong root token")
    if len(group["sites"]) != 1:
        return None
    site = group["sites"][0]
    if site["boundary"] != "IL" or not site["bytes"]:
        return None
    hits = []
    for idx, (call, body) in enumerate(zip(trace, trace[1:])):
        if (call["image"], call["token"], call["il"]) != (0, token, site["il"]):
            continue
        code = {"call": 0x28, "callvirt": 0x6F, "newobj": 0x73}[site["op"]]
        if (call["cil"] != code or call["operand"] != site["operand"] or call["service"]
                or call["target_token"] != site["token"] or call["op"] != "managed"):
            continue
        index = call["target_image"]
        if not 1 <= index <= len(fx) or fx[index - 1] != site["assembly"] + ".dll":
            continue
        if (body["entry"] == 1 and body["pc"] == body["il"] == 0
                and (body["service"] & 0x80000000) == 0
                and body["closed"] == call["target_closed"] and body["id"] == call["symbol"]
                and body["image"] == index and body["token"] == site["token"]
                and body["backend"] == "interp" and body["icount"] == call["icount"] + 1
                and body["step"] == call["step"] + 1):
            if any(ev["id"] == body["id"] and (ev["service"] & 0x80000000) != 0
                   and ev["symbol"] == body["id"] for ev in trace[idx + 1:]):
                continue
            hits.append(call)
    return hits[0] if len(hits) == 1 else None


def observation(folder, run, call, trace, identity, images):
    data = dict(identity=identity, images=images, run=run, trace=trace)
    raw = json.dumps(data, sort_keys=True, separators=(",", ":")).encode()
    key = hashlib.sha256(raw).hexdigest()
    (folder / "blobs" / key).write_bytes(raw)
    return dict(case_id=run["case_id"], **identity, backend="interp", source="original_il",
                image=images[call["target_image"]], token=f'{call["target_token"]:08X}',
                call_site=f'{images[0]}:{call["token"]:08X}:IL_{call["il"]:04X}:step{call["step"]}:body',
                raw=key)


def compare(group, x, reference, row, fx=clients.FX):
    name, arg, expected = reference.split("\t")
    require((name, int(arg)) == (group["method"], x) == (row["method"], row["argument"]), "row drift")
    require(row["parity"], f"observer diverged for {name}({arg})")
    if row["status"]:
        require(row["failure"]["status"] == row["status"] and row["result"] is None and not row["trace"],
                "ambiguous rejection")
        status, hit = "REJECTED", None
    else:
        require(row["failure"] is None and type(row["result"]) is int, "missing result")
        status = "MATCH" if row["result"] == int(expected) else "DIFFER"
        hit = entry(group, row["trace"], fx)
    run = dict(case_id=group["member"]["case_id"], method=name, part=group["part"], argument=x,
               reference=int(expected), result=row["result"], status=status, code=row["status"],
               failure=row["failure"], direct_il=bool(hit))
    return run, hit


def classification(runs):
    states = {run["status"] for run in runs}
    if "DIFFER" in states:
        return "DIFFER"
    if "REJECTED" in states:
        return "REJECTED" if len(states) == 1 else "PARTIAL"
    return "MATCH"


def report(out, groups, results, keys, summary, gaps, pins):
    client_inputs = json.loads((out / "clients/inputs.json").read_text(encoding="utf-8"))
    files = client_inputs["sha256"]
    fx = tuple(client_inputs.get("framework", clients.FX))
    work = out / "oracle"
    for name in ("expected.tsv", "requests.tsv", "calls.jsonl", "Surface.dll"):
        require(pins[name] == digest(work / name), "reference drift")
    require(all(files[name] == pins[name] for name in ("requests.tsv", "Surface.dll")), "input mismatch")
    identity = dict(application=files["Surface.dll"], corpus=summary["implementation_sha256"],
                    header=files["header"], library=files["library"], runner="NovaCLR", target="win-x64")
    images = [identity["application"]] + [files[name] for name in fx]
    folder = out / "Surface"
    (folder / "blobs").mkdir(parents=True)
    reference = (work / "expected.tsv").read_text(encoding="utf-8").splitlines()
    planned = ((g, x) for g in groups for x in g["values"])
    events, runs, members, rejects = [], [], defaultdict(list), defaultdict(list)
    for (group, x), expected, row in zip(planned, reference, results, strict=True):
        run, hit = compare(group, x, expected, row, fx)
        run["row"] = len(runs)
        runs.append(run)
        members[run["case_id"]].append(run)
        if hit:
            events.append(observation(folder, run, hit, row["trace"], identity, images))
        if run["failure"]:
            f = run["failure"]
            key = (f["status"], f["stage"], f["image_index"], f["token"], f["il_offset"], f["diagnostic"])
            rejects[key].append(run)
    save(folder / "runs.json", runs)
    table(folder / "events.csv", gaps.EVENTS, events)
    save(out / "rejections.json", [
        dict(status=key[0], stage=key[1], image_index=key[2], token=f"{key[3]:08X}", il=key[4],
             diagnostic=key[5], calls=len(batch), declarations=len({r["case_id"] for r in batch}),
             rows=[r["row"] for r in batch])
        for key, batch in sorted(rejects.items(), key=lambda item: -len(item[1]))])
    observed = {e["case_id"] for e in events}
    table(out / "declarations.csv", ("case_id", "state", "sources"), (
        dict(case_id=k, state="REVIEW_REQUIRED" if k in observed else "NOT_RUN",
             sources="original_il" if k in observed else "") for k in sorted(keys)))
    behavior = [dict(case_id=k, state=classification(batch), calls=len(batch),
                     direct_il=sum(r["direct_il"] for r in batch),
                     match=sum(r["status"] == "MATCH" for r in batch),
                     rejected=sum(r["status"] == "REJECTED" for r in batch))
                for k, batch in sorted(members.items())]
    table(out / "behavior.csv", tuple(behavior[0]), behavior)
    data = dict(identity=identity, inventory=gaps.PIN, declarations=len(keys), selected=len(members),
                unselected=len(keys) - len(members), wrappers=len(groups),
                unique_bindings=sum(len(g["sites"]) == 1 for g in groups),
                paired=sum(g["part"] == "hi" for g in groups),
                four_words=sum(g["part"] == "bits3" for g in groups), calls=len(runs),
                runs=Counter(r["status"] for r in runs), codes=Counter(r["code"] for r in runs),
                behavior=Counter(b["state"] for b in behavior),
                direct_all_match=sum(b["calls"] == b["match"] == b["direct_il"] for b in behavior),
                mapped=Counter(e["source"] for e in events), review=len(observed),
                not_run=len(keys) - len(observed), distinct_bodies=len({(e["image"], e["token"]) for e in events}),
                diagnostics=Counter(r["failure"]["diagnostic"] for r in runs if r["failure"]),
                release=False)
    if "profile" in client_inputs:
        data["profile"] = client_inputs["profile"]
    save(out / "summary.json", data)
    return data
