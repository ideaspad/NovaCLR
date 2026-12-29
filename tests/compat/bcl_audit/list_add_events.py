"""Bind a parsed .NET 10.0.14 Int32 List.Add tree to its direct callvirt site."""
from linked_events import LinkedFrame
from list_add_linked import ADD, CORE, check_add
from migration import require


# CoreLib caller MethodDef, IL location and original operand for each edge.
# Array.Copy is a service at set_Capacity, never a managed method entry.
ADD_TOKEN = "0600A450"
EDGES = {
    "0600A451": (ADD_TOKEN, "IL_0036", "0A00204E"),
    "0600A461": ("0600A451", "IL_000B", "0A00204F"),
    "0600A463": ("0600A461", "IL_0003", "0A002057"),
    "0600A444": ("0600A461", "IL_0008", "0A002058"),
    "0600027E": ("0600A444", "IL_003D", "0600027E"),
}


def verify_add(frame, caller_hash, site, route):
    """Check a complete root from parse_events against an independent six-column site."""
    require(route in ("empty", "fast", "copy"), "unknown List.Add route")
    name, pc, opcode, operand, root, method = site
    require(name == root and opcode == "6F" and operand.startswith("0A"), "indirect List.Add site")
    edge = (root, caller_hash, method, pc, operand, CORE, ADD_TOKEN, ADD)
    require(isinstance(frame, LinkedFrame) and frame.row == edge, f"wrong List.Add root at {site}")
    check_add(frame, caller_hash, route)
    for event in frame.events():
        if event.row[6] != ADD_TOKEN:
            require(event.row[:5] == (root, CORE, *EDGES[event.row[6]]),
                    f"wrong List.Add edge at {event.row}")
