#ifndef NOVACLR_VM_TYPED_DICTIONARY_CURSOR_H
#define NOVACLR_VM_TYPED_DICTIONARY_CURSOR_H

#include "vm/typed/int_map.h"

#include <array>
#include <map>

namespace novaclr::vm::typed {

// Dictionary, KeyCollection and ValueCollection share entry storage. Their
// enumerators are three distinct nested value types, even for Int32,Int32.
struct DictionaryCursor {
    enum Projection : uint8_t { Pairs, Keys, Values, Variants };
    enum Target : uint8_t {
        Create, Construct, Advance, Current, Dispose, MakePair, VersionError, VersionText,
        ViewGetter, ViewCtor, ObjectCtor, ViewCount, MapCount, NullError, ArgumentName,
        LoadResource, NewException, NewNullException, Size
    };
    enum Field : uint8_t {
        None, Dictionary, Version, Index, ReturnType, Item, MapVersion, Count, Entries,
        Link, EntryKey, EntryValue, PairKey, PairValue, ViewCache, ViewDictionary, FreeCount
    };
    struct Body {
        Function fn;
        std::vector<Field> fields;
        std::vector<Target> calls;
    };
    std::array<Body, Size> bodies;
    const Image* image = nullptr;
    const Module* module = nullptr;
    std::map<uint32_t, std::u16string> literals;
    size_t literal_units = 0;
    size_t bytes = 0;
    Projection projection = Pairs;

    uint32_t family() const { return map_hash + projection * 3u; }

    static Projection select(const Call& call) {
        if (call.builtin != Builtin::IntMap) return Variants;
        if (call.owner == Type{Kind::IntMap, map_hash}) {
            if (call.id == static_cast<uint32_t>(MapOp::Keys)) return Keys;
            if (call.id == static_cast<uint32_t>(MapOp::Values)) return Values;
        }
        if (call.owner.kind != Kind::IntMap && call.owner.kind != Kind::MapCursor) return Variants;
        if (call.owner.token == map_hash) return Pairs;
        if (call.owner.token == map_hash + 3) return Keys;
        if (call.owner.token == map_hash + 6) return Values;
        return Variants;
    }

    static Target entry(const Call& call) {
        const auto part = select(call);
        if (part == Variants) return Size;
        const auto op = static_cast<MapOp>(call.id);
        if (call.owner.kind == Kind::IntMap) {
            if (op == MapOp::Cursor) return Create;
            if (part == Pairs) return Size;
            if (call.owner.token == map_hash) return ViewGetter;
            if (op == MapOp::Construct) return ViewCtor;
            if (op == MapOp::Count) return ViewCount;
            return Size;
        }
        if (op == MapOp::Advance) return Advance;
        if (op == MapOp::Current) return Current;
        if (op == MapOp::Dispose) return Dispose;
        return Size;
    }
};

}  // namespace novaclr::vm::typed
#endif
