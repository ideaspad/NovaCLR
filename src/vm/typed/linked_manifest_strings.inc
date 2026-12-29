// Bound inside Program's constructor against one authenticated CoreLib.
// Signatures use TypeDefOrRef encodings from the current image. Generic
// signatures stay open here. Each call closes them in resolve().
string_type = bind.owner(text);
const auto value_base = (bind.owner("System.ValueType") & mask) << 2;
for (const auto* owner : {writable, runtime_handle, type_handle, method_table}) {
    const auto row = bind.owner(owner) & mask;
    require(t.get(2, row, 3) == value_base && core.classes.at(bind.owner(owner)).sealed,
            "wrong manifest value type");
}
require(t.get(2, bind.owner(writable) & mask, 0) == 0x100109, "wrong mutable span flags");
bind.pair_layout(writable, bind.field(writable, "_reference", 0x23, {6, 0x10, 0x13, 0}),
                 bind.field(writable, "_length", 0x21, {6, 8}));

add(Id::Join, {text, "Concat", 0x96, 0, {0, 2, 14, 14, 14}, K::Text, {K::Text, K::Text},
               {7, 1, 8}, {K::Int}});
add(Id::JoinSpans, {text, "Concat", 0x96, 0, bind.span_signature({0, 3, 14}, 3),
                    K::Text, {K::Span, K::Span, K::Span},
                    bind.span_signature({7, 3, 8, 14}, 1, 3, writable), {K::Int, K::Text, K::Writable}});
add(Id::EmptyTest, {text, "IsNullOrEmpty", 0x96, 0, {0, 1, 2, 14}, K::Int, {K::Text}});
add(Id::CopyString, {text, "CopyStringContent", 0x91, 0, {0, 3, 1, 14, 8, 14},
                     K::Void, {K::Text, K::Int, K::Text}});
add(Id::ReadLength, {span, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::ReadRef}});
add(Id::WriteCtor, {writable, ".ctor", 0x1883, 0x100, {0x20, 2, 1, 0x10, 0x13, 0, 8},
                    K::Void, {K::Self, K::CharRef, K::Int}});
add(Id::WriteLength, {writable, "get_Length", 0x886, 0, {0x20, 0, 8}, K::Int, {K::WriteRef}});
add(Id::CopyTo, {span, "CopyTo", 0x86, 0x100, bind.span_signature({0x20, 1, 1}, 1, 0x13, writable),
                 K::Void, {K::ReadRef, K::Writable}});
auto slice = bind.span_signature({0x20, 1}, 1, 0x13, writable);
slice.push_back(8);
add(Id::Slice, {writable, "Slice", 0x86, 0x100, slice, K::Writable, {K::WriteRef, K::Int}});

#include "vm/typed/linked_string_memory.inc"

// Guard targets are resolved even though they are unreachable for
// in-bounds Char copies. Refuse execution if those invariants are violated.
add(Id::ShortDestination, {"System.ThrowHelper", "ThrowArgumentException_DestinationTooShort",
                           0x93, 0, {0, 0, 1}, K::Void, {}});
add(Id::Bounds, {"System.ThrowHelper", "ThrowArgumentOutOfRangeException", 0x93, 0, {0, 0, 1}, K::Void, {}});
add(Id::TooLong, {"System.ThrowHelper", "ThrowOutOfMemoryException_StringTooLong",
                  0x93, 0, {0, 0, 1}, K::Void, {}});
