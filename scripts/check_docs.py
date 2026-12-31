"""NovaCLR documentation and reference checks. No NovaCLR binary is required."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / "docs"
CONTRACT = DOC / "contracts"
EXAMPLES = DOC / "examples"
ABI_SAMPLES = (ROOT / "tests/kernel/consumer/main.c", ROOT / "tests/kernel/abi/contract.c",
               ROOT / "tests/kernel/scalar/scalar.c", ROOT / "tests/kernel/framework/framework.c",
               ROOT / "tests/kernel/static/host.c", ROOT / "tests/kernel/drain/drain.c",
               EXAMPLES / "kernel/timer.c", ROOT / "tests/kernel/host_values/consumer.c",
               ROOT / "tests/kernel/profile/consumer.c")


def check(condition, message):
    if not condition:
        raise ValueError(message)


def read(path):
    return path.read_text(encoding="utf-8")


def links(path):
    body = re.sub(r"```.*?```", "", read(path), flags=re.S)
    for url in re.findall(r"\]\(([^)]+)\)", body):
        if url.startswith(("https://", "http://", "#")):
            continue
        target = (path.parent / url.split("#")[0]).resolve()
        check(target.is_relative_to(ROOT) and target.is_file(), f"{path}: {url}")
        yield target


def unique(pattern, path):
    values = re.findall(pattern, read(path), re.M)
    check(values and len(values) == len(set(values)), f"{path}: missing/duplicate IDs")
    return set(values)


def check_completion(task_file, ident, section):
    # Examples in code blocks cannot serve as evidence for the task.
    prose = re.sub(r"```.*?```|`[^`\n]*`", "", section, flags=re.S)
    refs = re.findall(r"\[复验证据\]\(([^)]+)\)", prose)
    check(refs, f"{ident}: missing local evidence link [复验证据](...)")
    for ref in refs:
        path = Path(ref.split("#", 1)[0])
        target = (task_file.parent / path).resolve()
        check(not path.anchor and target.is_relative_to(ROOT) and target != task_file.resolve()
              and target.is_file() and target.stat().st_size > 0,
              f"{ident}: invalid evidence file {ref}")
    pending = re.search(r"^\s*(?:[-+*]|\d+[.)])\s+\[ \]", prose, re.M)
    check(not pending, f"{ident}: DONE task has unchecked items")


def check_task_readiness(task_file):
    """Check implementation notes for open work and evidence links for completed work."""
    template = read(DOC / "templates/task-template.md")
    required = re.findall(r"^## (.+)$", template, re.M)
    check(len(required) == 7 and len(set(required)) == 7, "Task template: expected seven sections")
    body = read(task_file)
    statuses = {"TODO", "READY", "ACTIVE", "BLOCKED", "DONE"}
    rows = [row for row in body.splitlines() if row.startswith("| TASK-")]
    for row in rows:
        fields = [col.strip() for col in row.strip("|").split("|")]
        ident, status = fields[0], fields[2]
        check(status in statuses, f"{ident}: invalid status {status}")
        if status not in {"READY", "ACTIVE", "DONE"}:
            continue
        section = body.split("## " + ident + " ", 1)[1].split("\n## ", 1)[0]
        if status == "DONE":
            check_completion(task_file, ident, section)
            continue
        refs = re.findall(r"\[实施单\]\(([^)]+)\)", section)
        check(len(refs) <= 1, f"{ident}: multiple task briefs")
        if refs:
            brief = (task_file.parent / refs[0]).resolve()
            check(brief.is_relative_to(DOC) and brief.suffix == ".md", f"{ident}: invalid brief")
            section = read(brief)
            check(re.match(r"^# " + ident + r"\s", section), f"{ident}: wrong brief")
        for heading in required:
            match = re.search(r"^#{2,3} " + re.escape(heading) +
                              r"\n(.*?)(?=^#{2,3} |\Z)", section, re.M | re.S)
            check(match and match[1].strip(), f"{ident}: missing task brief section {heading}")
    print("Task readiness structure OK")


def documents():
    pages = [x for x in ROOT.glob("*.md") if x.is_file()]
    for folder in ("docs", "scripts", "tests", "src"):
        pages.extend((ROOT / folder).rglob("*.md"))
    for p in pages:
        s = read(p)
        check(s.startswith("# ") and s.count("```") % 2 == 0, f"{p}: heading/fence")
        width = 0
        for i, line in enumerate(re.sub(r"```.*?```", "", s, flags=re.S).splitlines(), 1):
            if not line.startswith("|"):
                width = 0
                continue
            count = len(re.findall(r"(?<!\\)\|", line))
            width = width or count
            check(count == width, f"{p} table line near {i}")
    graph = {p: set(links(p)) for p in pages}
    index = DOC / "README.md"
    for p in pages:
        if p.is_relative_to(DOC) and p != index:
            check(p in graph[index], f"Not indexed: {p}")
    owners = {
        "REQ": (DOC / "product/PRD.md", r"^\| (REQ-\d{3}) \|"),
        "BR": (DOC / "domain/business-rules.md", r"^\| (BR-\d{3}) \|"),
        "TASK": (DOC / "tasks/TASKS.md", r"^## (TASK-\d{3}) "),
        "TEST": (DOC / "development/acceptance.md", r"^## (TEST-\d{3}) "),
    }
    targets = {}
    for kind, (p, pattern) in owners.items():
        ids = unique(pattern, p)
        if kind == "TASK":
            check(ids == unique(r"^\| (TASK-\d{3}) \|", p), "TASK summary mismatch")
        targets.update({item: p for item in ids})
    check_task_readiness(owners["TASK"][0])
    for group, prefix in [("design", "DESIGN"), ("adr", "ADR")]:
        for p in (DOC / group).glob("[0-9]*.md"):
            ident = prefix + "-" + p.name.split("-")[0]
            s = read(p)
            check(s.startswith("# " + ident + " ") and ident not in targets, p)
            targets[ident] = p
            if group == "design":
                check(re.findall(r"^## (\d+)\. ", s, re.M) == list(map(str, range(1, 13))), p)
            else:
                match = re.search(r"## 状态\s+(\w+)", s)
                check(match and match[1] in {"Accepted", "Proposed", "Rejected",
                                            "Deprecated", "Superseded"}, p)
                check(f"]({p.name}) | {match[1]} |" in read(p.parent / "README.md"), p)
    matrix = DOC / "tasks/TRACEABILITY.md"
    traced = set()
    rows = [line for line in read(matrix).splitlines() if line.startswith("| [REQ-")]
    check(len(rows) == sum(key.startswith("REQ-") for key in targets), "Trace row count")
    for line in rows:
        pairs = re.findall(r"\[([A-Z]+-\d+)[^\]]*\]\(([^)]+)\)", line)
        check([x.split("-")[0] for x, _ in pairs] ==
              ["REQ", "ADR", "BR", "DESIGN", "TASK", "TEST"], line)
        for ident, url in pairs:
            check(targets.get(ident) == (matrix.parent / url).resolve(), f"{ident}: {url}")
            traced.add(ident)
        design = read(targets[pairs[3][0]])
        check(all(ident in design for ident, _ in pairs), f"Design mismatch: {line}")
        for pos in (4, 5):
            ident = pairs[pos][0]
            section = read(targets[ident]).split("## " + ident + " ", 1)[1].split("\n## ", 1)[0]
            check(pairs[0][0] in section and pairs[3][0] in section, f"{ident} references")
    check(set(targets) - traced == {"TASK-000"}, f"Untraced: {set(targets) - traced}")
    print(f"Docs OK: {len(pages)} pages, {sum(map(len, graph.values()))} local links, "
          f"{len(rows)} trace rows")


def contract_source(path, *, keep_strings=False):
    """Ignore comments and sample literals without removing the C linkage declaration."""
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"',
                  lambda m: m[0] if keep_strings and m[0].startswith('"') else ' ',
                  read(path), flags=re.S)


# Frozen contract assertions. Never derive the expected widths, field order or
# status numbers from the same header or catalog that is being checked.
R0_SLOTS = {
    "create": "NCR_Handle *context",
    "diagnostic": "uint8_t *buffer, uint32_t capacity, uint32_t *needed",
    "close": "NCR_Handle context",
}
R1_SLOTS = {
    "load": "NCR_Handle context, NCR_Bytes pe, NCR_Handle *image",
    "seal": "NCR_Handle context",
    "resolve": "NCR_Handle context, NCR_Handle image, NCR_Bytes type_name, "
               "NCR_Bytes method_name, NCR_Bytes signature, NCR_Handle *method",
    "invoke_i32": "NCR_Handle context, NCR_Handle method, const int32_t *args, "
                  "uint32_t count, int32_t *result",
    "failure_info": "uint32_t version, NCR_FailureInfo *info, uint32_t capacity, uint32_t *needed",
}
R3_SLOTS = {"load_framework": "NCR_Handle context, NCR_Bytes pe, NCR_Handle *image"}
R6_SLOTS = {"seal_static": "NCR_Handle context, uint32_t package_id"}
R7_SLOTS = {
    "start_timer": "NCR_Handle context, NCR_Handle method, uint32_t delay_ms, "
                   "int32_t value, uint64_t *request",
    "cancel_timer": "NCR_Handle context, uint64_t request",
    "request_close": "NCR_Handle context",
    "advance": "NCR_Handle context, NCR_AsyncProgress *progress, NCR_CloseReport *report, "
               "uint32_t capacity, uint32_t *needed",
}
R8_SLOTS = {
    "resolve_values": R1_SLOTS["resolve"],
    "invoke_values": "NCR_Handle context, NCR_Handle method, const NCR_Value *args, uint32_t count, "
                     "const NCR_Callback *callback, NCR_Value *result, NCR_Handle *exception",
    "release_ref": "NCR_Handle context, NCR_Handle reference",
}
R9_SLOTS = {
    "seal_profile": "NCR_Handle context, const NCR_Profile *profile, "
                    "const NCR_TracingProvider *tracing",
}
R8_STATUSES = {"CALLBACK_FAILED": 13}
R0_STATUSES = {"OK": 0, "VERSION_MISMATCH": 1, "BAD_ARGUMENT": 2, "STALE_HANDLE": 3,
               "WRONG_STATE": 4, "LIMIT_EXCEEDED": 7, "BUFFER_TOO_SMALL": 9, "INTERNAL_ERROR": 10}
R1_STATUSES = {"BAD_IMAGE": 5, "RESOLUTION_FAILED": 6, "UNSUPPORTED": 8, "OUT_OF_MEMORY": 11}
R3_STATUSES = {"MANAGED_EXCEPTION": 12}


def check_kernel_header(header):
    """Match the small public C declaration grammar, including non-function fields."""
    def tokens(source):
        return re.findall(r'\w+|[^\s]', source)

    def slots(signatures):
        return " ".join(f"NCR_Status (NCR_CALL *{name})({args});"
                        for name, args in signatures.items())

    layouts = {
        "NCR_Api": "uint32_t size; uint32_t major; " + slots(R0_SLOTS),
        "NCR_Bytes": "const uint8_t *ptr; uint32_t size;",
        "NCR_FailureInfo": """
            uint32_t version; uint32_t size; uint64_t request_id;
            NCR_Handle context; NCR_Handle image; NCR_Handle method; uint64_t steps;
            NCR_Status status; uint32_t stage; uint32_t effects; uint32_t health;
            uint32_t disposition; uint32_t token; uint32_t il_offset; uint32_t file_offset;
        """,
        "NCR_ApiR1": "NCR_Api base; " + slots(R1_SLOTS),
        "NCR_ApiR3": "NCR_ApiR1 base; " + slots(R3_SLOTS),
        "NCR_ApiR6": "NCR_ApiR3 base; " + slots(R6_SLOTS),
        "NCR_AsyncProgress": """
            uint64_t request; uint64_t steps; uint32_t event; uint32_t live;
            uint32_t producers; uint32_t ready; int32_t result; NCR_Status status;
        """,
        "NCR_CloseReport": """
            NCR_Handle context; uint64_t request; NCR_Status status;
            uint32_t il_offset; uint32_t reserved[2];
        """,
        "NCR_ApiR7": "NCR_ApiR6 base; " + slots(R7_SLOTS),
        "NCR_Value": "uint32_t kind; uint32_t reserved; uint64_t bits;",
        "NCR_Callback": """
            NCR_Handle image; uint32_t token; uint32_t reserved;
            NCR_HostCallback invoke; void *user;
        """,
        "NCR_ApiR8": "NCR_ApiR7 base; " + slots(R8_SLOTS),
        "NCR_Profile": """
            uint32_t version; uint32_t size; uint32_t capabilities;
            uint32_t max_tickets_per_wait; uint64_t max_worker_steps;
            uint32_t max_resources; uint32_t reserved;
        """,
        "NCR_TraceEvent": """
            uint32_t event_id; uint32_t level; uint64_t keywords;
            uint32_t arg_count; uint32_t reserved;
            uint64_t scalar_args[8]; uint8_t arg_kinds[8];
        """,
        "NCR_TracingHostGate": """
            uint32_t version; uint32_t size; void *runtime_context;
            NCR_TraceEnterCallback try_enter_callback;
            NCR_TraceUpdateEnable update_enable_state;
            NCR_TraceExitCallback exit_callback;
            NCR_TraceConfirmQuiescent confirm_quiescent;
        """,
        "NCR_TracingProvider": """
            uint32_t version; uint32_t size; uint32_t quiescence_mode;
            uint32_t max_transfer_bytes; uint32_t provider_mask; uint32_t reserved;
            void *user;
            NCR_TraceRegister register_source;
            NCR_TraceSetMetadata set_metadata;
            NCR_TraceRevoke revoke_source;
            NCR_TracePollQuiescent poll_quiescent;
            NCR_TraceRelease release_source;
            NCR_TraceWriteEvent write_event;
        """,
        "NCR_ApiR9": "NCR_ApiR8 base; " + slots(R9_SLOTS),
    }
    for name, fields in layouts.items():
        block = re.search(rf"typedef\s+struct\s+{name}\s*\{{([^{{}}]*)\}}\s*{name}\s*;", header)
        check(block and tokens(block[1]) == tokens(fields), f"ABI prefix or fields mismatch: {name}")
        header = header[:block.start()] + name + header[block.end():]

    # R0 status enumerators retain their original definition. Later statuses
    # use signed, fixed-width constants, unlike unsigned failure record metadata.
    values = ", ".join(f"NCR_{name} = {value}" for name, value in R0_STATUSES.items())
    enum = re.search(r"enum\s*\{([^{}]*)\}\s*;", header)
    check(enum and tokens(enum[1]) == tokens(values), "Missing, changed or duplicate ABI statuses")
    header = header[:enum.start()] + header[enum.end():]
    constants = {"API_MAJOR": 1, "FAILURE_VERSION": 1, "EFFECT_ENTERED": 1,
                 "EFFECT_MAY_HAVE_WRITTEN": 2, "EFFECT_RESULT_COMMITTED": 4,
                 "PROFILE_VERSION": 1, "TRACING_PROVIDER_VERSION": 1,
                 "TRACING_GATE_VERSION": 1, "CAP_RUNTIME_LIFETIME": 1,
                 "CAP_PLATFORM_EVENT_TRACING": 2, "TRACE_PROVIDER_ETW": 1,
                 "TRACE_PROVIDER_EVENTPIPE": 2, "TRACE_INFO_SET_TRAITS": 2,
                 "TRACE_EVENT_MAX_ARGS": 8}
    for group, labels in {
        "STAGE": "NONE QUERY CREATE CLOSE LOAD SEAL RESOLVE INVOKE PREPARE EXECUTE "
                 "START_TIMER CANCEL_TIMER ADVANCE RELEASE_REF",
        "EVENT": "PENDING COMPLETED CANCELED RELEASED CLOSED FAILED",
        "HEALTH": "UNKNOWN HEALTHY FAULTED",
        "DISPOSITION": "UNKNOWN CONTINUE CLOSE_ONLY",
        "TRACE_QUIESCENCE": "LOCAL EXTERNAL",
        "TRACE_RELEASE": "EXPLICIT EARLY_INIT FINALIZED DOMAIN_CLOSE DOMAIN_FAULT",
        "TRACE_OUTCOME": "COMPLETED UNKNOWN FAILED",
        "TRACE_ARG": "NONE I32 I64 UTF8",
    }.items():
        constants.update((f"{group}_{label}", i) for i, label in enumerate(labels.split()))
    constants.update((f"VALUE_{label}", i) for i, label in
                     enumerate(("I32", "I64", "F32", "F64", "OBJECT"), start=1))
    expected = {f"NCR_{key}": f"UINT32_C({value})" for key, value in constants.items()}
    expected.update({f"NCR_{key}": f"INT32_C({value})"
                     for key, value in (R1_STATUSES | R3_STATUSES | R8_STATUSES).items()})
    macro = re.compile(r"^[ \t]*#define[ \t]+(NCR_(?!CALL\b)\w+)[ \t]+([^\n]*)$", re.M)
    definitions = macro.findall(header)
    check(len(definitions) == len(expected) and
          {key: value.strip() for key, value in definitions} == expected, "ABI macro mismatch")

    # Reject other exports, conditional declarations, packing directives and
    # changes to the calling convention, aliases or negotiated output type.
    check(tokens(macro.sub("", header)) == tokens("""
        #ifndef NOVACLR_API_H
        #define NOVACLR_API_H
        #include <stdint.h>
        #if defined(_WIN32)
        #define NCR_CALL __cdecl
        #else
        #define NCR_CALL
        #endif
        #ifdef __cplusplus
        extern "C" {
        #endif
        typedef uint64_t NCR_Handle;
        typedef int32_t NCR_Status;
        NCR_Api NCR_Bytes NCR_FailureInfo NCR_ApiR1 NCR_ApiR3
        NCR_ApiR6 NCR_AsyncProgress NCR_CloseReport NCR_ApiR7 NCR_Value
        typedef NCR_Status (NCR_CALL *NCR_HostCallback)(void *user, int32_t input, int32_t *output);
        NCR_Callback NCR_ApiR8
        NCR_Profile NCR_TraceEvent
        typedef NCR_Status (NCR_CALL *NCR_TraceEnterCallback)(void *runtime_context,
            uint64_t registration_id, uint64_t *callback_lease);
        typedef NCR_Status (NCR_CALL *NCR_TraceUpdateEnable)(void *runtime_context,
            uint64_t registration_id, uint64_t callback_lease, uint32_t enabled, uint32_t level,
            uint64_t match_any_keyword, uint64_t match_all_keyword);
        typedef void (NCR_CALL *NCR_TraceExitCallback)(void *runtime_context,
            uint64_t registration_id, uint64_t callback_lease);
        typedef NCR_Status (NCR_CALL *NCR_TraceConfirmQuiescent)(void *runtime_context,
            uint64_t registration_id);
        NCR_TracingHostGate
        typedef NCR_Status (NCR_CALL *NCR_TraceRegister)(void *user, uint32_t provider_kind,
            const uint8_t *guid, const uint8_t *name, uint32_t name_size,
            const NCR_TracingHostGate *gate, uint64_t registration_id, uint64_t *native_handle);
        typedef NCR_Status (NCR_CALL *NCR_TraceSetMetadata)(void *user, uint64_t native_handle,
            uint32_t info_class, const uint8_t *data, uint32_t data_size);
        typedef void (NCR_CALL *NCR_TraceRevoke)(void *user, uint64_t native_handle,
            uint32_t release_reason);
        typedef NCR_Status (NCR_CALL *NCR_TracePollQuiescent)(void *user, uint64_t native_handle,
            uint32_t *quiescent);
        typedef NCR_Status (NCR_CALL *NCR_TraceRelease)(void *user, uint64_t native_handle,
            uint32_t release_reason, uint32_t *outcome);
        typedef NCR_Status (NCR_CALL *NCR_TraceWriteEvent)(void *user, uint64_t native_handle,
            const NCR_TraceEvent *event, const uint8_t *payload, uint32_t payload_size);
        NCR_TracingProvider NCR_ApiR9
        NCR_Status NCR_CALL ncr_query(uint32_t major, uint32_t minimum_size, const NCR_Api **api);
        #ifdef __cplusplus
        }
        #endif
        #endif
    """), "ABI linkage, declarations or query mismatch")


def check_kernel_abi():
    """Check each consumer against its own negotiated view, never the union of calls."""
    check_kernel_header(contract_source(ROOT / "include/novaclr/api.h", keep_strings=True))
    prefix = ["ncr_query", *R0_SLOTS]
    scalar = [*prefix, *R1_SLOTS]
    framework = [*scalar, *R3_SLOTS]
    static = [*framework, *R6_SLOTS]
    names = [*static, *R7_SLOTS, *R8_SLOTS, *R9_SLOTS]
    contract = read(CONTRACT / "ABI.md").split("## NY23")[0]
    section = contract.split("### 操作与输出\n", 1)
    check(len(section) == 2, "ABI operation table missing")
    table = re.findall(r"^\| ([a-z_]\w*) \|", section[1].split("\n### ", 1)[0], re.M)
    check(table == names, f"ABI table mismatch: {table}")
    events = re.findall(r"^\| NCR_EVENT_(\w+) \|", contract, re.M)
    check(events == "PENDING COMPLETED CANCELED FAILED RELEASED CLOSED".split(),
          "ABI event catalog mismatch")
    # A nested prefix can be reached without naming every intermediate struct.
    views = [
        ((), prefix), ((), prefix), ((1,), scalar), ((1, 3), framework),
        ((1, 6), static), ((1, 6, 7), [*framework, *R7_SLOTS]),
        ((1, 7), ["ncr_query", "create", "load", "seal", "resolve", "invoke_i32",
                  "start_timer", "request_close", "advance", "close"]),
        ((1, 3, 6, 7, 8), [*framework, "start_timer", *R8_SLOTS]),
        ((1, 3, 6, 7, 8, 9), [*static, "request_close", "advance", *R8_SLOTS, *R9_SLOTS]),
    ]
    for sample, (types, operations) in zip(ABI_SAMPLES, views, strict=True):
        generation = max(types, default=0)
        code = contract_source(sample)
        used_views = set(re.findall(r"\bNCR_ApiR(\d+)\b", code))
        check(used_views == {str(n) for n in types},
              f"{sample.name} ABI generation mismatch: {sorted(used_views)}")
        if generation:
            check(re.search(r"\bncr_query\s*\(\s*NCR_API_MAJOR\s*,\s*"
                            rf"sizeof\s*\(\s*NCR_ApiR{generation}\s*\)\s*,", code),
                  f"{sample.name} ABI negotiation must request the full R{generation} table")
        calls = re.findall(r"(?:\b(ncr_\w+)|(?:->|\.)\s*(\w+))\s*\(", code)
        used = {direct or slot for direct, slot in calls}
        check(used == set(operations), f"{sample.name} ABI mismatch: {sorted(used ^ set(operations))}")
    current = read(CONTRACT / "error-codes.md").split("## NY23")[0]
    catalog = re.findall(r"^\| (\d+) \| (\w+) \|", current, re.M)
    statuses = R0_STATUSES | R1_STATUSES | R3_STATUSES | R8_STATUSES
    values = sorted((value, f"NCR_{key}") for key, value in statuses.items())
    check(catalog == [(str(value), key) for value, key in values], "ABI error catalog mismatch")
    return names


def bcl_audit_contracts():
    from jsonschema import Draft202012Validator

    schema = json.loads(read(CONTRACT / "bcl-audit.schema.json"))
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)
    original = {"bcl-054", "bcl-phase1", "bcl-phase2"}
    batches = original | {"bcl-phase3", "bcl-values", "bcl-scale", "bcl-mixed", "bcl-signed"}
    for batch in sorted(batches):
        folder = DOC / "evidence" / batch
        summary = json.loads(read(folder / "summary.json"))
        validator.validate(summary)
        hashes = summary["hashes"]
        if batch in original:
            check("linked.json" not in hashes, f"{batch}: unexpected event summary")
        else:
            expected = hashlib.sha256((folder / "linked.json").read_bytes()).hexdigest()
            check(hashes.get("linked.json") == expected, f"{batch}: missing or mismatched event summary")
        for key, value in (("other.csv", "0" * 64), ("ledger.csv", "x" * 64),
                           ("linked.json", "0" * 64 + "\n")):
            bad = {**summary, "hashes": {**hashes, key: value}}
            check(not validator.is_valid(bad), f"{batch}: invalid {key} accepted")
    print(f"BCL audit summaries OK: {len(batches)} batches")


def priority_evidence_contracts():
    # Only the per-task changes are checked in. Full ledgers need raw host captures.
    batches = (
        ("transitions", "ledger", {"totals.csv"}),
        ("widths", "widths", set()),
        ("receivers", "receivers", {"profiles.csv"}),
        ("indexing", "indexing", set()),
        ("hex", "hex", set()),
        ("signed-bigmul", "signed", set()),
        ("product", "product", set()),
        ("char-compare", "char_compare", set()),
        ("rotate", "rotate", set()),
        ("extrema", "extrema", set()),
        ("readonly", "readonly", set()),
        ("bit-operations", "bit_operations", set()),
        ("number", "number", set()),
        ("int-magnitude", "int_magnitude", set()),
        ("magnitude", "magnitude", set()),
        ("readonly-remaining", "readonly_remaining", set()),
        ("whitespace", "whitespace", set()),
        ("decimal-sign", "decimal_sign", set()),
        ("float-steps", "float_steps", set()),
        ("integer-extrema", "integer_extrema", set()),
        ("float-powers", "float_powers", set()),
        ("decimal-magnitude", "decimal_magnitude", set()),
        ("char-categories", "char_categories", set()),
        ("integer-bits", "integer_bits", set()),
        ("span-getters", "span_getters", {"sites.csv"}),
        ("float-signs", "float_signs", set()),
        ("span-slices", "span_slices", {"sites.csv"}),
        ("writable-span", "writable_span", {"sites.csv"}),
        ("decimal-object", "decimal_object", set()),
        ("char-predicates", "char_predicates", set()),
        ("integer-power", "integer_power", set()),
        ("span-elements", "span_elements", set()),
        ("wrapped-signs", "wrapped_signs", set()),
        ("constrained-order", "constrained_order", set()),
        ("decimal-integer", "decimal_integer", set()),
        ("integer-graph", "integer_graph", set()),
        ("decimal-create", "decimal_create", set()),
        ("wrapped-classifiers", "wrapped_classifiers", set()),
        ("wide-create", "wide_create", set()),
        ("half-destination", "half_destination", set()),
    )
    for batch, suite, extra in batches:
        folder = DOC / "evidence" / f"bcl-{batch}"
        required = {"by-task.csv", "changes.csv", "declarations.csv"} | extra
        for line in read(folder / "outputs.sha256").splitlines():
            fields = line.split()
            check(len(fields) == 2 and re.fullmatch("[0-9a-f]{64}", fields[0]),
                  f"{batch}: invalid output digest")
            digest, name = fields
            check(name in required, f"{batch}: unknown or duplicate output {name}")
            required.remove(name)
            if name != "declarations.csv":
                check(hashlib.sha256((folder / name).read_bytes()).hexdigest() == digest,
                      f"{batch}: wrong digest for {name}")
        check(not required, f"{batch}: missing output digests {sorted(required)}")
        if suite in {"product", "char_compare", "rotate", "extrema", "readonly",
                     "bit_operations", "number",
                     "int_magnitude", "magnitude", "readonly_remaining",
                     "whitespace", "decimal_sign",
                     "float_steps", "integer_extrema", "float_powers",
                     "decimal_magnitude", "char_categories", "integer_bits",
                     "span_getters", "float_signs", "span_slices",
                     "writable_span",
                     "decimal_object", "char_predicates", "integer_power",
                     "span_elements", "wrapped_signs", "constrained_order",
                     "decimal_integer",
                     "integer_graph", "decimal_create", "wrapped_classifiers",
                     "wide_create", "half_destination"}:
            run([sys.executable, "-B", str(ROOT / "tests/compat/bcl_audit" / f"priority_{suite}.py"),
                 "--verify", str(folder)])
        run([sys.executable, "-B", str(ROOT / "tests/compat/bcl_audit" / f"test_priority_{suite}.py")])
    audit = ROOT / "tests/compat/bcl_audit"
    run([sys.executable, "-B", str(audit / "priority_span_history.py"),
         "--verify", str(DOC / "evidence/bcl-span-history")])
    run([sys.executable, "-B", str(audit / "test_priority_span_history.py")])
    run([sys.executable, "-B", str(audit / "priority_joint.py"), "--pair", "Y39-NY2",
         "--verify", str(DOC / "evidence/bcl-joint-integer")])
    run([sys.executable, "-B", str(audit / "test_priority_joint.py")])
    for name in ("interpolation", "execution_paths"):
        archive = DOC / "evidence" / ("bcl-" + name.replace("_", "-"))
        run([sys.executable, "-B", str(audit / f"priority_{name}.py"), "--verify", str(archive)])
        run([sys.executable, "-B", str(audit / f"test_priority_{name}.py"), "--archive", str(archive)])
    print(f"BCL compact evidence OK: {len(batches)} batches (no raw trace replay)")


def contracts():
    import yaml
    from jsonschema import Draft202012Validator

    spec = yaml.safe_load(read(CONTRACT / "openapi.yaml"))
    check(spec["openapi"] == "3.1.0" and spec["paths"] == {}, "Unexpected HTTP surface")
    ref = spec["components"]["schemas"]["CaseRecord"]["$ref"]
    check(ref == "./case.schema.json", "Wrong schema reference")
    schema = json.loads(read(CONTRACT / ref))
    Draft202012Validator.check_schema(schema)
    v = Draft202012Validator(schema)
    example = json.loads(read(CONTRACT / "case.example.json"))
    v.validate(example)
    good = {**example, "status": "PASS", "actual": "0,4,10", "revision": "synthetic",
            "input_sha256": "1" * 64, "backend": "interpreter"}
    del good["reason"]
    v.validate(good)
    for bad in [{**good, "input_sha256": "bad"}, {**good, "backend": "reference"},
                {**example, "status": "PASS"}, {**good, "status": "FAIL"},
                {**example, "actual": "0"}, {**good, "unknown": True}]:
        check(not v.is_valid(bad), f"Schema accepted invalid case: {bad}")
    bcl_audit_contracts()
    priority_evidence_contracts()
    names = check_kernel_abi()
    run([sys.executable, "-B", str(ROOT / "tests/test_benchmark.py")])
    print("Benchmark evidence replay and rejection tests OK (no live timing)")
    print(f"Contracts OK: {len(names)} declarations, 2 valid and 6 rejected records")


def run(args, cwd=ROOT):
    proc = subprocess.run(args, cwd=cwd, capture_output=True, timeout=120)
    if proc.returncode:
        raise RuntimeError(f"{args} failed ({proc.returncode})\n"
                           + (proc.stdout + proc.stderr).decode("utf-8", "replace"))
    return proc.stdout.decode("utf-8", "replace").strip()


def native(toolchain="gcc"):
    sources = [str(path) for path in ABI_SAMPLES]
    include = str(ROOT / "include")
    for cc, lang, standard in [("gcc", "c", "c11"), ("g++", "c++", "c++17")]:
        if toolchain == "msvc":
            run(["cl", "/nologo", "/TC" if lang == "c" else "/TP", "/std:" + standard,
                 "/W4", "/WX", "/Zs", "/utf-8", "/I", include, *sources])
        else:
            run([cc, "-x", lang, "-std=" + standard, "-Wall", "-Wextra", "-Werror",
                 "-fsyntax-only", "-I", include, *sources])
    print(f"Native declarations OK: C11, C++17 ({toolchain}, no linking)")


def probe():
    with tempfile.TemporaryDirectory(prefix="novaclr-reference-") as tmp:
        path = Path(tmp)
        for name in ["Program.cs", "Probe.csproj"]:
            shutil.copyfile(EXAMPLES / "Probe" / name, path / name)
        sdk = run(["dotnet", "--version"], path)
        check(sdk.startswith("10."), f"Expected SDK 10, got {sdk}")
        # vcvars64 sets Platform=x64 and would insert x64 in the output path.
        run(["dotnet", "build", "-c", "Release", "-p:Platform=AnyCPU", "-p:NuGetAudit=false",
             "--disable-build-servers"], path)
        dll = path / "bin/Release/net10.0/Probe.dll"
        out = run(["dotnet", str(dll)], path).splitlines()
        check(out == ["0", "4", "10", "10", "0", "7"], f"Unexpected reference: {out}")
        print("Microsoft .NET reference OK:", sdk, out, hashlib.sha256(dll.read_bytes()).hexdigest())


def vectors():
    source = read(DOC / "integrations/novaengine-validation.md")
    keys = re.findall(r"`([0-9a-f]{12})`", source)
    rows = run([sys.executable, str(EXAMPLES / "rules_vectors.py")]).splitlines()
    check(len(rows) == len(keys) == 4, "Expected 4 vectors")
    for tick, (row, key) in enumerate(zip(rows, keys), 1):
        num, before, after, digest = row.split()
        check(int(num) == tick and len(bytes.fromhex(before)) == 64, row)
        payload = bytes.fromhex(after)
        check(len(payload) == 128 and hashlib.sha256(payload).hexdigest() == digest
              and digest[:12] == key, row)
    print("Engine protocol reference OK: 4 vectors (no engine execution)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    checks = [contracts, native, probe, vectors]
    for func in checks:
        parser.add_argument("--" + func.__name__, action="store_true")
    parser.add_argument("--all", action="store_true")
    parser.add_argument("--toolchain", choices=("gcc", "msvc"), default="gcc",
                        help="compiler for --native or --all (default: gcc)")
    options = parser.parse_args()
    try:
        documents()
        if options.all:
            run([sys.executable, "-B", str(ROOT / "tests/test_task_docs.py")])
            print("Task handover regression tests OK")
            run([sys.executable, "-B", str(ROOT / "tests/kernel/test_contract_docs.py")])
            print("Kernel ABI documentation rejection and recovery OK")
        for func in checks:
            if options.all or getattr(options, func.__name__):
                if func is native:
                    native(options.toolchain)
                else:
                    func()
    except Exception as exc:
        print(f"FAILED: {exc}", file=sys.stderr)
        sys.exit(1)
