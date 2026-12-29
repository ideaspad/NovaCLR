"""Exact Stream-to-MemoryStream callvirt edges shared by the memory-stream audit cases."""
from decimal_cases import CORE

STREAM = "System.IO.MemoryStream::"
SLOTS = {
    ("0600942E", "IL_0001", "06009104", "0600942C", "get_CanWrite"),
    ("0600943A", "IL_0003", "06009107", "0600943B", "get_Length"),
}
VIRTUAL_CALLS = frozenset((CORE, caller, pc, slot, CORE, target, STREAM + name)
                          for caller, pc, slot, target, name in SLOTS)
