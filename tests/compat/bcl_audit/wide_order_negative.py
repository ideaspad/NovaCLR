"""Replay controlled corruptions of real application and fixed traces in memory."""
from migration import require
from wide_order_records import join


def rejected(sites, dispatch, events, image, priority=False):
    """Run after a positive join. Every mutation preserves the source records."""
    checks = []

    def reject(name, audit=dispatch, managed=events):
        try:
            join(sites, audit, managed, image, priority)
        except ValueError:
            checks.append(name)
            return
        raise ValueError("accepted corrupted record " + name)

    def change(name, records, at, column, replacement):
        data = records.copy()
        fields = list(data[at])
        require(fields[column] != replacement, "no mutation " + name)
        fields[column] = replacement
        data[at] = tuple(fields)
        if records is dispatch:
            reject(name, audit=data)
        else:
            reject(name, managed=data)

    example = sites[0]
    outer = dispatch.index(example.outer_call)
    inner = dispatch.index(example.inner_call)
    event = events.index(example.events(image)[-1])
    reject("missed outer", audit=dispatch[:outer] + dispatch[outer + 1:])
    reject("extra outer", audit=dispatch[:outer + 1] + dispatch[outer:])
    change("wrong closed instance", dispatch, outer, 3, "2BFFFFFF")
    change("wrong operand", dispatch, inner, 3, "0AFFFFFF")
    change("wrong constrained result", dispatch, inner + 1, 3, example.slot)
    change("wrong calling image", events, event, 1, "a" * 64)
    change("wrong slot", events, event, 6, example.slot)
    change("same rid foreign image", events, event, 5, image)
    change("wrong entry", events, event, 0, "Entry::Unknown")
    change("wrong il", events, event, 3, "IL_FFFF")
    change("wrong call", events, event, 4, "06000001")
    change("wrong declaring type", events, event, 7, "System.Int64::Sign")
    reject("missing return", managed=events[:event] + events[event + 1:])
    reject("duplicate return", managed=events[:event + 1] + events[event:])
    reverse = events.copy()
    reverse[event - 1], reverse[event] = reverse[event], reverse[event - 1]
    reject("inverted events", managed=reverse)
    native = next(s for s in sites if s.outcome()[2] == "10119")
    change("float converted", dispatch, dispatch.index(native.outcome()), 2, "20000")
    if not priority:
        reject("orphan result", audit=dispatch + [example.outcome()])
        change("termination", events, event, 8, "throw")
        helper = next(i for i, row in enumerate(events) if row[0] == "Entry::Narrow" and row[6] == "0600068C")
        change("grandchild", events, helper, 2, "0600068B")
        service = next(i for i, row in enumerate(dispatch) if row[2] == "1000A")
        change("different callback", dispatch, service, 3, "00000001")
        change("wrong continuation", dispatch, service + 1, 3, "2B000002")
        swapped = next(i for i, row in enumerate(events) if row[0] == "Entry::SameSlots")
        change("same width other receiver", events, swapped, 6, "060028BE")
    return len(checks)
