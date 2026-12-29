"""Controlled NovaCLR-only refusals. The reference process never blocks or loads a variant."""
from fixture import require

PENDING = "pending async operation cannot leave invocation"
BLOCKED = "pending task cannot block the current invocation"


def reject(method):
    return ["Deferred", method] + ["0"] * 5


def scenarios(data):
    cases = data.cases
    for name, reason, label in (
            ("Drop", PENDING, "IL_0000"), ("LoseSource", PENDING, "IL_0000"),
            ("ForbiddenThread", "unsupported thread static reference", "IL_0005"),
            ("Flowing", "unsupported deferred task subscription", "IL_0000")):
        yield name, [reject(name), cases[-1]], label, reason
    for name, label in (("BlockTask", "IL_000D"), ("BlockValue", "IL_0010")):
        yield name, cases[:3] + [reject(name)] + cases[3:10] + cases[-1:], label, BLOCKED
    # CompleteAndBlock calls FinishOnly and then deliberately tries to read a
    # second, still pending source. The reference executes only FinishOnly.
    name = "CompleteAndBlock"
    yield name, [cases[-9], reject(name), *cases[-6:-3], *cases[-2:]], "IL_0019", BLOCKED


def variants(data):
    def altered(raw, pos, change):
        require(data.image.count(raw) == 1 and 0 <= pos <= len(raw) - len(change), "Ambiguous PE input")
        at = data.image.index(raw) + pos
        result = data.image[:at] + change + data.image[at + len(change):]
        require(result != data.image and len(result) == len(data.image), "Missing PE edit")
        return result

    for label, field, offset, tag in (("task-result", "result", 5, 0x1c), ("task-source", "input", 5, 2),
                                      ("value-kind", "value", 2, 0x12)):
        _, blob = data.fields["Deferred", field]
        require(blob[:2] == b"\x06\x15" and len(blob) == 6 and blob[-2:] == b"\x01\x08", "Unexpected field")
        yield label, "Begin", altered(bytes([len(blob)]) + blob, offset + 1, bytes([tag]))
    for label, method, op, name in (("wrong-store", "Begin", 0x80, "input"),
                                     ("invalid-address", "Direct", 0x7f, "value")):
        token = data.tokens["Deferred::" + method]
        field = data.fields["Deferred", name][0]
        target = data.fields["Deferred", "result"][0]
        body = data.code[token]
        old = bytes([op]) + int(field, 16).to_bytes(4, "little")
        offset = body.index(old)
        require(data.sites[token, f"IL_{offset:04X}"][:2] == (op, field), "Unexpected field access")
        yield label, method, altered(body, offset + 1, int(target, 16).to_bytes(4, "little"))
