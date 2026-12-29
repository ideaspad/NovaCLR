"""Exact synchronization and forwarding edges for .NET 10.0.14 stream wrappers."""
from decimal_cases import CORE
from memory_slots import VIRTUAL_CALLS
from migration import require

SYNC = "System.IO.Stream+SyncStream::"
MEMORY = "System.IO.MemoryStream::"
NULL = "System.IO.Stream+NullStream::"
MONITOR = "System.Threading.Monitor::"
# Wrapper, callvirt PC, Stream declaration, MemoryStream override, NullStream override, finally call PC.
SLOTS = {
    "Flush":     ("0600917B", "IL_0017", "06009119", "06009431", "0600915A", "IL_0022"),
    "Read":      ("0600917C", "IL_001A", "06009135", "0600943E", "06009160", "IL_0026"),
    "ReadByte":  ("0600917E", "IL_0017", "06009137", "06009442", "06009164", "IL_0023"),
    "Write":     ("06009183", "IL_001A", "0600913C", "06009449", "06009165", "IL_0025"),
    "WriteByte": ("06009185", "IL_0018", "0600913E", "0600944D", "06009169", "IL_0023"),
}
SYNC_CALLS = VIRTUAL_CALLS | {
    (CORE, wrapper, pc, slot, CORE, target, owner + name)
    for name, (wrapper, pc, slot, memory, empty, _) in SLOTS.items()
    for owner, target in ((MEMORY, memory), (NULL, empty))
}


def check_sync(frame, name, root, *, empty=False, failed=False):
    """Check the full critical section and return its underlying stream frame."""
    wrapper, pc, slot, normal, null, release = SLOTS[name]
    require(frame.row == (*root, wrapper, SYNC + name), frame.row)
    entry = frame.row[0]
    require(len(frame.children) == 3, f"wrong lock scope at {entry}")
    enter, inner, leave = frame.children
    for method, child, site, token, guard, fast, service, operation in (
        ("Enter", enter, "IL_000C", "06003E36", "IL_000B", "IL_0011", "06003E2F", "TryEnter_FastPath"),
        ("Exit", leave, release, "06003E3B", "IL_0002", "IL_0008", "06003E38", "Exit_FastPath"),
    ):
        require(child.row == (entry, CORE, wrapper, site, token, CORE, token, MONITOR + method)
                and child.outcome == "return" and len(child.children) == 2, "wrong Monitor call")
        check, boundary = child.children
        require(check.row == (entry, CORE, token, guard, "06000C99", CORE, "06000C99",
                              "System.ArgumentNullException::ThrowIfNull") and check.outcome == "return",
                "missing Monitor guard")
        require(boundary.row == (entry, CORE, token, fast, service, CORE, service, MONITOR + operation)
                and boundary.event == "service", "wrong Monitor boundary")
    target, owner = (null, NULL) if empty else (normal, MEMORY)
    require(inner.row == (entry, CORE, wrapper, pc, slot, CORE, target, owner + name), inner.row)
    require(frame.outcome == inner.outcome == ("unwind" if failed else "return"), "wrong wrapper outcome")
    return inner
