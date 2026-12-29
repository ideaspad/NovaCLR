#include "vm/typed/value_layout.h"
#include "vm/typed/values.h"

#include "metadata/tables.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>

namespace {

using novaclr::gc::Heap;
using novaclr::gc::Ref;
using novaclr::metadata::Image;
using novaclr::metadata::ParseError;
using novaclr::metadata::PeView;
using novaclr::metadata::Tables;
using novaclr::metadata::parse_image;
using novaclr::vm::typed::ValueLayout;
using novaclr::vm::typed::ValueSlot;
using novaclr::vm::typed::ValuePool;
using novaclr::vm::typed::ValueReference;
using novaclr::vm::typed::Kind;
using novaclr::vm::typed::Plan;
using novaclr::vm::typed::Storage;
using novaclr::vm::typed::StorageError;
using Layouts = std::map<std::string, ValueLayout>;

void check(bool success, int line) {
    if (!success) {
        std::fprintf(stderr, "value_layout_test failed at line %d\n", line);
        std::exit(1);
    }
}

Layouts compare(const Image& image, std::ifstream& oracle) {
    Layouts layouts;
    for (int i = 0; i < 25; ++i) {
        std::string name;
        uint32_t token, size, fields;
        check(static_cast<bool>(oracle >> name >> token >> size >> fields), __LINE__);
        const auto layout = ValueLayout::load(image, token);
        const auto& type = layout.descriptor();
        std::printf("%s size=%u fields=%zu roots=%zu\n", name.c_str(), type.size_bytes,
                    type.fields.size(), type.reference_offsets.size());
        check(type.name == name && type.token == token && type.mvid == image.mvid, __LINE__);
        check(type.size_bytes == size && type.fields.size() == fields, __LINE__);
        for (const auto& field : type.fields) {
            uint32_t id, offset;
            check((oracle >> id >> offset) && field.token == id && field.offset_bytes == offset,
                  __LINE__);
        }
        size_t roots;
        check((oracle >> roots) && type.reference_offsets.size() == roots, __LINE__);
        for (auto offset : type.reference_offsets) {
            uint32_t expected;
            check((oracle >> expected) && expected == offset, __LINE__);
        }
        check(layouts.emplace(name, layout).second, __LINE__);
    }
    return layouts;
}

void test_copies(const Image& image, const Layouts& layouts, std::ifstream& oracle) {
    int32_t original, copied, shared;
    check(static_cast<bool>(oracle >> original >> copied >> shared), __LINE__);
    const auto& leaf = layouts.at("Leaf");
    const auto scalar = leaf.descriptor().fields.at(0).offset_bytes;
    const auto reference = leaf.descriptor().reference_offsets.at(0);
    Heap heap;
    heap.set_stress(true);
    Ref expected = 0;
    {
        ValueSlot target(heap, leaf);
        {
            ValueSlot source(heap, ValueLayout::load(image, leaf.descriptor().token));
            expected = heap.allocate(4);
            int32_t value = -15;
            check(expected && source.write_ref(reference, expected), __LINE__);
            check(source.write_bytes(scalar, &value, sizeof(value)), __LINE__);
            const auto barriers = heap.stats().barriers;
            check(target.copy_from(source) && heap.stats().barriers > barriers, __LINE__);
            check(source.write_ref(reference, 0), __LINE__);
            ++value;
            check(source.write_bytes(scalar, &value, sizeof(value)), __LINE__);
            value = 0;
            check(source.read_bytes(scalar, &value, sizeof(value)) && value == original, __LINE__);
        }
        check(heap.collect() && heap.alive(expected), __LINE__);
        ValueSlot wrong(heap, layouts.at("SameSize"));
        Heap second;
        ValueSlot foreign(second, leaf);
        check(!target.copy_from(wrong) && !target.copy_from(foreign), __LINE__);
        // A changed PE timestamp preserves both MVID and every metadata row.
        auto changed = image.bytes;
        const size_t pe = novaclr::metadata::ByteReader(changed).read32(0x3c);
        changed.at(pe + 8) ^= 1;
        const auto distinct = parse_image(changed.data(), changed.size());
        check(distinct.mvid == image.mvid && distinct.sha256 != image.sha256, __LINE__);
        ValueSlot different_image(heap, ValueLayout::load(distinct, leaf.descriptor().token));
        check(!target.copy_from(different_image), __LINE__);
        check(target.copy_from(target) && !target.write_ref(reference, UINT64_MAX), __LINE__);
        int32_t value = 0;
        check(!target.write_bytes(reference + 4, &value, 4), __LINE__);
        check(!target.read_bytes(SIZE_MAX, &value, 1) && !target.write_ref(scalar, 0), __LINE__);
        check(target.read_bytes(scalar, &value, 4) && value == copied, __LINE__);
        Ref result = 0;
        check(target.read_ref(reference, result) && shared && result == expected, __LINE__);
    }
    check(heap.collect() && !heap.alive(expected) && heap.live_count() == 0, __LINE__);

    const auto& tree = layouts.at("Tree");
    ValueSlot source(heap, tree), destination(heap, tree);
    std::vector<Ref> refs;
    for (const auto offset : tree.descriptor().reference_offsets) {
        refs.push_back(heap.allocate(4));
        check(source.write_ref(offset, refs.back()), __LINE__);
    }
    using novaclr::gc::Slice;
    check(heap.step(1, 4096) == Slice::Pending, __LINE__);
    check(destination.copy_from(source), __LINE__);
    for (const auto offset : tree.descriptor().reference_offsets) {
        check(source.write_ref(offset, 0), __LINE__);
    }
    check(heap.step(64, 4096) == Slice::Complete && heap.collect(), __LINE__);
    for (size_t i = 0; i < refs.size(); ++i) {
        Ref found = 0;
        check(destination.read_ref(tree.descriptor().reference_offsets[i], found) &&
              found == refs[i] && heap.alive(found), __LINE__);
    }

    ValueSlot packed(heap, layouts.at("Packed")), copy(heap, layouts.at("Packed"));
    uint32_t bytes = 0x81234567;
    check(packed.write_bytes(1, &bytes, 4) && copy.copy_from(packed), __LINE__);
    bytes = 0;
    check(copy.read_bytes(1, &bytes, 4) && bytes == 0x81234567, __LINE__);
}

template<class Action>
void reject_pool(int32_t status, Action action) {
    try {
        action();
    } catch (const StorageError& error) {
        check(status == error.status && error.reason && error.reason[0], __LINE__);
        return;
    }
    check(false, __LINE__);
}

void test_pool(const Image& image, const Layouts& layouts, std::ifstream& oracle) {
    Plan plan;
    plan.image = &image;
    const auto& pair = layouts.at("Pair").descriptor();
    const auto& held = layouts.at("Holder").descriptor();
    const auto& outer = layouts.at("Envelope").descriptor();
    const auto x = pair.fields.at(0).token;
    const auto y = pair.fields.at(1).token;
    const auto head = held.fields.at(0).token;
    const auto inner = held.fields.at(1).token;
    const auto tail = held.fields.at(2).token;
    const auto nested = outer.fields.at(0).token;
    plan.fields[x].owner = pair.token;
    plan.fields[inner].owner = held.token;
    ValuePool values(plan);
    values.validate(outer.token);
    check(!values.type(0) && !values.clone(0) && !values.read_i32(0, x) &&
          !values.read_value(0, inner), __LINE__);
    const auto root = values.create(outer.token);
    const auto holder = values.field_address(root, nested);
    const auto alias = values.field_address(holder, inner);
    check(root == 1 && values.type(alias) == pair.token, __LINE__);
    const auto first = values.create(pair.token);
    values.write_i32(first, x, INT32_MIN);
    values.write_i32(first, y, -27);
    values.write_value(holder, inner, first);
    values.write_i32(holder, head, 65534);
    values.write_i32(holder, tail, -5);
    const auto clone = values.clone(root);
    const auto snapshot = values.clone(alias);
    values.write_i32(alias, y, values.read_i32(alias, y) + 1);
    const auto copied = values.read_value(values.read_value(clone, nested), inner);
    const auto compare_next = [&](int32_t actual) {
        int32_t expected;
        check((oracle >> expected) && expected == actual, __LINE__);
    };
    compare_next(values.read_i32(copied, x));
    compare_next(values.read_i32(copied, y));
    compare_next(values.read_i32(values.read_value(holder, inner), y));
    compare_next(values.read_i32(snapshot, y));
    compare_next(values.read_i32(holder, head));
    compare_next(values.read_i32(holder, tail));
    const auto other = values.create(layouts.at("OtherPair").descriptor().token);
    reject_pool(3, [&] { values.write_value(holder, inner, other); });
    reject_pool(3, [&] { values.copy_into(alias, other); });
    reject_pool(3, [&] { values.write_i32(0, x, 1); });
    reject_pool(3, [&] { values.read_i32(root, x); });
    reject_pool(3, [&] { values.write_i32(holder, inner, 0); });
    reject_pool(3, [&] { values.read_value(alias, y); });
    reject_pool(3, [&] { values.clone(UINT32_MAX); });
    reject_pool(3, [&] { values.create(x); });
    const auto& explicit_refs = layouts.at("ExplicitRefs").descriptor();
    const auto& explicit_holder = layouts.at("ExplicitHolder").descriptor();
    const auto field = explicit_refs.fields.at(1).token;
    plan.fields[field] = {{Kind::Object}, explicit_refs.token};
    const auto owners = values.new_array(explicit_holder.token, 2);
    const auto second = values.element_address(owners, 1);
    const auto child = values.field_address(second, explicit_holder.fields.at(0).token);
    values.write_ref(child, field, {37, Kind::Object});
    check(values.root_owner(child) == owners && values.root_owner(second) == owners, __LINE__);
    std::vector<Ref> roots;
    std::set<uint32_t> delegates;
    values.append_roots(owners, roots, delegates);
    check(roots.size() == 1 && roots.front() == 37 && delegates.empty(), __LINE__);
    const auto saved = values.clone(second);
    values.copy_into(second, 0);
    roots.clear();
    values.append_roots(owners, roots, delegates);
    check(roots.empty() && !values.read_ref(child, field).bits, __LINE__);
    values.append_roots(saved, roots, delegates);
    check(roots.size() == 1 && roots.front() == 37, __LINE__);
    const auto& words = layouts.at("Word").descriptor();
    const auto& native_holder = layouts.at("NativeHolder").descriptor();
    const auto native_value = values.create(native_holder.token);
    const auto inside = values.field_address(native_value, native_holder.fields.at(0).token);
    values.write_bits(inside, words.fields.at(0).token, UINTPTR_MAX);
    const auto native_copy = values.clone(native_value);
    values.copy_into(native_value, 0);
    const auto word_copy = values.field_address(native_copy, native_holder.fields.at(0).token);
    check(!values.read_bits(inside, words.fields.at(0).token), __LINE__);
    check(values.read_bits(word_copy, words.fields.at(0).token) == UINTPTR_MAX, __LINE__);
    for (const auto name : {"UnsupportedArray"}) {
        reject_pool(5, [&] { values.validate(layouts.at(name).descriptor().token); });
    }
    for (const auto name : {"Plain", "Nested", "Union", "Wide", "WideHolder"}) {
        const auto& layout = layouts.at(name);
        check(!layout.integer_storage() && layout.numeric_storage(), __LINE__);
        values.validate(layout.descriptor().token);
    }
    check(values.read_i32(alias, y) == -26, __LINE__);
    values.copy_into(root, 0);
    compare_next(values.read_i32(alias, x));
    compare_next(values.read_i32(alias, y));
    values.copy_into(root, clone);
    check(values.read_i32(alias, y) == -27, __LINE__);
    values.write_value(holder, inner, 0);
    check(values.read_i32(alias, x) == 0 && values.read_i32(snapshot, x) == INT32_MIN, __LINE__);
    reject_pool(7, [&] {
        for (int i = 0; i < 65; ++i) {
            values.create(layouts.at("Large").descriptor().token);
        }
    });
    check(values.read_i32(snapshot, x) == INT32_MIN, __LINE__);
}

void test_field_copies(const Image& image, const Layouts& layouts, std::ifstream& oracle) {
    Plan plan;
    plan.image = &image;
    ValuePool values(plan);
    const auto& pair = layouts.at("Pair").descriptor();
    const auto x = pair.fields.at(0).token;
    const auto y = pair.fields.at(1).token;
    const auto& overlap = layouts.at("Overlap").descriptor();
    const auto root = values.create(overlap.token);
    const auto left = values.field_address(root, overlap.fields.at(0).token);
    const auto right = values.field_address(root, overlap.fields.at(1).token);
    const auto alternate = values.field_address(root, overlap.fields.at(2).token);
    const auto& other = layouts.at("OtherPair").descriptor();
    check(values.type(alternate) == other.token && left != alternate, __LINE__);
    reject_pool(3, [&] { values.copy_into(left, alternate); });
    const auto compare_next = [&](uint32_t id, uint32_t field) {
        int32_t expected;
        check((oracle >> expected) && values.read_i32(id, field) == expected, __LINE__);
    };
    const auto compare_pairs = [&] {
        for (auto id : {left, right}) {
            compare_next(id, x);
            compare_next(id, y);
        }
    };
    values.write_i32(left, x, 1);
    values.write_i32(left, y, 2);
    values.write_i32(right, y, 3);
    values.copy_into(right, left);
    compare_pairs();
    check(values.read_i32(alternate, other.fields.at(1).token) == values.read_i32(right, x),
          __LINE__);
    values.write_i32(right, x, 4);
    values.write_i32(right, y, 5);
    values.write_value(root, overlap.fields.at(0).token, right);
    compare_pairs();

    const auto& empty = layouts.at("Empty").descriptor();
    const auto& holder = layouts.at("EmptyHolder").descriptor();
    check(empty.size_bytes == 1 && holder.size_bytes == 3, __LINE__);
    const auto id = values.create(holder.token);
    const auto before = holder.fields.at(0).token;
    const auto middle = holder.fields.at(1).token;
    const auto after = holder.fields.at(2).token;
    values.write_i32(id, before, 255);
    values.write_i32(id, after, 123);
    const auto child = values.field_address(id, middle);
    const auto snapshot = values.clone(child);
    check(values.type(snapshot) == empty.token && child != snapshot, __LINE__);
    values.write_value(id, middle, snapshot);
    values.copy_into(child, 0);
    compare_next(id, before);
    compare_next(id, after);

    const auto& narrow = layouts.at("Narrow").descriptor();
    const auto numbers = values.create(narrow.token);
    for (int i = 0; i < 12; ++i) {
        int32_t n;
        check(static_cast<bool>(oracle >> n), __LINE__);
        for (const auto& field : narrow.fields) {
            values.write_i32(numbers, field.token, n);
        }
        for (const auto& field : narrow.fields) {
            compare_next(numbers, field.token);
        }
    }
    values.write_bits(numbers, narrow.fields.at(0).token, UINT64_MAX);
    values.write_bits(numbers, narrow.fields.at(2).token, UINT64_MAX);
    check(values.read_bits(numbers, narrow.fields.at(0).token) == 255 &&
          values.read_i32(numbers, narrow.fields.at(0).token) == -1, __LINE__);
    check(values.read_bits(numbers, narrow.fields.at(2).token) == 65535 &&
          values.read_i32(numbers, narrow.fields.at(2).token) == -1, __LINE__);
}

void test_wide_fields(const Image& image, const Layouts& layouts, std::ifstream& oracle) {
    Plan plan;
    plan.image = &image;
    const auto& holder = layouts.at("WideHolder").descriptor();
    const auto& wide = layouts.at("Wide").descriptor();
    const auto& overlay = layouts.at("Union").descriptor();
    const auto nested = holder.fields.at(1).token;
    const auto number = overlay.fields.at(0).token;
    const auto integer = overlay.fields.at(1).token;
    const auto tail = overlay.fields.at(2).token;
    const auto tail_bits = overlay.fields.at(3).token;
    for (const auto& field : wide.fields) {
        plan.fields[field.token].owner = wide.token;
    }
    ValuePool values(plan);
    const auto root = values.create(holder.token);
    const auto address = values.field_address(root, nested);
    const auto view = values.create(overlay.token);
    check(values.size_of(wide.token) == 30 && values.size_of(holder.token) == 31, __LINE__);
    const auto compare_bits = [&](uint32_t id, uint32_t field) {
        uint64_t expected;
        check((oracle >> expected) && values.read_bits(id, field) == expected, __LINE__);
    };
    for (size_t i = 1; i <= 4; ++i) {
        const auto token = wide.fields.at(i).token;
        check(values.read_bits(0, token) == 0, __LINE__);
        reject_pool(3, [&] { values.write_bits(0, token, 1); });
        reject_pool(3, [&] { values.write_i32(address, token, 1); });
        reject_pool(3, [&] { values.read_i32(address, token); });
        check(values.read_bits(address, token) == 0, __LINE__);
    }
    reject_pool(3, [&] { values.read_bits(root, nested); });
    reject_pool(3, [&] { values.write_bits(root, nested, 0); });
    reject_pool(3, [&] { values.read_bits(root, number); });
    for (int i = 0; i < 13; ++i) {
        uint64_t bits;
        check(static_cast<bool>(oracle >> bits), __LINE__);
        values.write_i32(address, wide.fields.at(0).token, 0x12);
        values.write_i32(address, wide.fields.at(5).token, 0x34);
        values.write_bits(address, wide.fields.at(1).token, bits);
        values.write_bits(address, wide.fields.at(2).token, ~bits);
        values.write_bits(address, wide.fields.at(3).token, bits);
        values.write_bits(address, wide.fields.at(4).token, bits);
        const auto saved = values.read_value(root, nested);
        values.copy_into(root, 0);
        for (const auto& field : wide.fields) {
            check(values.read_bits(address, field.token) == 0, __LINE__);
            compare_bits(saved, field.token);
        }
        values.write_bits(view, number, values.read_bits(saved, wide.fields.at(4).token));
        values.write_bits(view, tail, values.read_bits(saved, wide.fields.at(3).token));
        compare_bits(view, integer);
        compare_bits(view, tail_bits);
        values.write_bits(view, integer, ~bits);
        values.write_bits(view, tail_bits, ~bits);
        compare_bits(view, number);
        compare_bits(view, tail);
    }
}

void test_arrays(ValuePool& values, Storage& storage, const Layouts& layouts,
                 uint32_t source, std::ifstream& oracle) {
    const auto& outer = layouts.at("References").descriptor();
    const auto& tree = layouts.at("Tree").descriptor();
    const auto& leaf = layouts.at("Leaf").descriptor();
    const auto callback = outer.fields.at(0).token;
    const auto target = outer.fields.at(1).token;
    const auto data = outer.fields.at(2).token;
    const auto child = tree.fields.at(0).token;
    const auto items = tree.fields.at(3).token;
    const auto code = leaf.fields.at(0).token;
    const auto item = leaf.fields.at(1).token;
    const auto compare_next = [&](int32_t actual) {
        int32_t expected;
        check((oracle >> expected) && expected == actual, __LINE__);
    };
    const auto empty = values.new_array(outer.token, 0);
    const auto entries = values.new_array(outer.token, 65);
    const auto first = values.element_address(entries, 0);
    const auto end = values.element_address(entries, 64);
    const auto node = [&](uint32_t id) { return values.field_address(id, data); };
    const auto last = values.field_address(node(end), child);
    const auto shared = [&](uint32_t root, uint32_t field) {
        const auto left = values.read_ref(root, target);
        const auto right = values.read_ref(field, item);
        return left.kind == Kind::Object && right.kind == Kind::Object && left.bits == right.bits;
    };
    check(values.array_element_type(empty) == outer.token &&
          values.array_element_type(entries) == outer.token, __LINE__);
    compare_next(values.array_length(empty));
    compare_next(values.array_length(entries));
    compare_next(values.read_i32(last, code));
    compare_next(!values.read_ref(last, item).bits && !values.read_ref(first, target).bits &&
                 !values.read_ref(node(first), items).bits);
    values.copy_into(first, source);
    values.copy_into(end, first);
    const auto snapshot = values.clone(end);
    const auto saved = values.field_address(node(snapshot), child);
    values.write_i32(last, code, -64);
    storage.set_element(values.read_ref(node(first), items).bits, 0, 234);
    compare_next(values.read_i32(values.field_address(node(first), child), code));
    compare_next(values.read_i32(last, code));
    compare_next(values.read_i32(saved, code));
    compare_next(shared(first, last));
    compare_next(storage.element(values.read_ref(node(snapshot), items).bits, 0));
    values.copy_into(end, 0);
    compare_next(values.read_i32(last, code));
    compare_next(!values.read_ref(last, item).bits);
    compare_next(!values.read_ref(end, target).bits && !values.read_ref(end, callback).bits);
    compare_next(shared(first, saved));
    values.copy_into(end, snapshot);
    compare_next(values.read_i32(last, code));
    compare_next(shared(snapshot, last));

    const auto exception = [&](auto action) {
        std::string expected;
        check(static_cast<bool>(oracle >> expected), __LINE__);
        try {
            action();
        } catch (const StorageError& error) {
            check(error.status == 6 && expected == error.reason, __LINE__);
            return;
        }
        check(false, __LINE__);
    };
    exception([&] { values.new_array(outer.token, -1); });
    exception([&] { values.array_length(0); });
    exception([&] { values.element_address(0, -1); });
    exception([&] { values.element_address(empty, 0); });
    exception([&] { values.element_address(entries, -1); });
    exception([&] { values.element_address(entries, 65); });
    check((oracle >> std::ws).eof(), __LINE__);

    // Empty ranges between arrays must not capture another array's addresses.
    const auto& pair = layouts.at("Pair").descriptor();
    const auto& other = layouts.at("OtherPair").descriptor();
    for (int i = 0; i < 64; ++i) {
        check(values.new_array(pair.token, 0) != empty, __LINE__);
    }
    const auto pairs = values.new_array(pair.token, 2);
    const auto slot = values.element_address(pairs, 1);
    check(values.type(slot) == pair.token && values.type(first) == outer.token, __LINE__);
    values.write_i32(slot, pair.fields.at(0).token, 99);
    const auto different = values.element_address(values.new_array(other.token, 1), 0);
    reject_pool(3, [&] { values.copy_into(slot, different); });
    check(values.read_i32(slot, pair.fields.at(0).token) == 99, __LINE__);
    check(values.read_i32(values.element_address(pairs, 0), pair.fields.at(0).token) == 0,
          __LINE__);
    reject_pool(3, [&] { values.clone(entries); });
    reject_pool(3, [&] { values.array_length(source); });
    reject_pool(3, [&] { values.element_address(end, 0); });
    reject_pool(3, [&] { values.array_length(UINT32_MAX); });
    reject_pool(3, [&] { values.new_array(code, 1); });
    reject_pool(5, [&] { values.write_ref(last, item, {entries, Kind::StructArray}); });
    const auto& overlay = layouts.at("Union").descriptor();
    check(values.array_length(values.new_array(overlay.token, 0)) == 0, __LINE__);
    const auto overlays = values.new_array(overlay.token, 2);
    const auto one = values.element_address(overlays, 1);
    values.write_bits(one, overlay.fields.at(1).token, 0x3ff0000000000000ull);
    check(values.read_bits(one, overlay.fields.at(0).token) == 0x3ff0000000000000ull, __LINE__);
    check(!values.read_bits(values.element_address(overlays, 0), overlay.fields.at(0).token), __LINE__);
    reject_pool(5, [&] { values.new_array(layouts.at("Tag").descriptor().token, 1); });
    reject_pool(7, [&] { values.new_array(outer.token, INT32_MAX); });
    reject_pool(7, [&] { values.new_array(layouts.at("Large").descriptor().token, 64); });
    check(values.element_address(entries, 64) == end &&
          values.field_address(node(end), child) == last && shared(snapshot, last), __LINE__);
}

void test_reference_fields(const Image& image, const Layouts& layouts, std::ifstream& oracle) {
    Plan plan;
    plan.image = &image;
    const PeView pe(image.bytes);
    const Tables tables(pe);
    uint32_t payload_type = 0;
    for (uint32_t row = 1; row <= tables.count(2); ++row) {
        if (tables.string(tables.get(2, row, 1)) == "Payload") {
            payload_type = 0x02000000u | row;
        }
    }
    check(payload_type != 0, __LINE__);
    const auto& outer = layouts.at("References").descriptor();
    const auto& tree = layouts.at("Tree").descriptor();
    const auto& leaf = layouts.at("Leaf").descriptor();
    const auto callback = outer.fields.at(0).token;
    const auto target = outer.fields.at(1).token;
    const auto data = outer.fields.at(2).token;
    const auto child = tree.fields.at(0).token;
    const auto text = tree.fields.at(2).token;
    const auto items = tree.fields.at(3).token;
    const auto code = leaf.fields.at(0).token;
    const auto item = leaf.fields.at(1).token;
    plan.classes[payload_type].instance_supported = true;
    for (auto token : {outer.token, tree.token, leaf.token}) {
        plan.classes[token].value_type = true;
    }
    plan.fields[callback] = {{Kind::Delegate}, outer.token};
    plan.fields[target] = {{Kind::Object, payload_type}, outer.token};
    plan.fields[text] = {{Kind::String}, tree.token};
    plan.fields[items] = {{Kind::Array}, tree.token};
    plan.fields[item] = {{Kind::Object}, leaf.token};
    Storage storage(plan);
    const ValueReference object{storage.object(payload_type), Kind::Object};
    const ValueReference array{storage.array(1), Kind::Array};
    // The other pools have independent ID spaces. Deliberately reuse the same
    // numeric ID so that a lost runtime tag cannot pass an identity check.
    const ValueReference action{object.bits, Kind::Delegate};
    const ValueReference string{object.bits, Kind::String};
    ValuePool values(plan);
    const auto root = values.create(outer.token);
    const auto nested = values.field_address(root, data);
    const auto alias = values.field_address(nested, child);
    const auto is = [&](uint32_t id, uint32_t field, ValueReference expected) {
        const auto ref = values.read_ref(id, field);
        return ref.bits == expected.bits && ref.kind == expected.kind;
    };
    check(is(0, item, {}) && is(alias, item, {}), __LINE__);
    values.write_ref(root, callback, action);
    values.write_ref(root, target, object);
    values.write_ref(nested, text, string);
    values.write_ref(nested, items, array);
    values.write_i32(alias, code, 42);
    values.write_ref(alias, item, object);
    storage.set_element(array.bits, 0, 10);
    const auto boxed = values.clone(root);
    const auto saved = values.read_value(nested, child);
    storage.set_element(array.bits, 0, 91);
    values.write_i32(alias, code, 43);
    values.write_ref(alias, item, string);
    const auto copy = values.clone(boxed);
    const auto snapshot = values.read_value(copy, data);
    const auto copied = values.read_value(snapshot, child);
    const auto compare_next = [&](int32_t actual) {
        int32_t expected;
        check((oracle >> expected) && expected == actual, __LINE__);
    };
    compare_next(values.read_i32(alias, code));
    compare_next(values.read_i32(saved, code));
    compare_next(values.read_i32(copied, code));
    compare_next(is(alias, item, string));
    compare_next(is(saved, item, object));
    compare_next(is(copied, item, values.read_ref(copy, target)));
    compare_next(is(copy, callback, action));
    compare_next(is(snapshot, items, array));
    compare_next(storage.element(values.read_ref(snapshot, items).bits, 0));
    values.write_value(root, data, 0);
    compare_next(values.read_i32(alias, code));
    compare_next(is(alias, item, {}));
    compare_next(is(nested, text, {}) && is(nested, items, {}));
    compare_next(is(root, target, object));
    values.copy_into(root, 0);
    compare_next(is(root, target, {}) && is(root, callback, {}));
    compare_next(is(copy, target, object) && is(snapshot, text, string));
    values.write_value(root, data, snapshot);
    check(is(alias, item, object) && is(nested, items, array), __LINE__);
    values.write_ref(alias, item, {0, Kind::Object});
    check(is(alias, item, {}) && is(copied, item, object), __LINE__);
    values.copy_into(root, boxed);
    check(is(alias, item, object) && is(root, target, object), __LINE__);

    reject_pool(3, [&] { values.read_bits(alias, item); });
    reject_pool(3, [&] { values.write_bits(alias, item, 0); });
    reject_pool(3, [&] { values.read_i32(alias, item); });
    reject_pool(3, [&] { values.field_address(alias, item); });
    reject_pool(3, [&] { values.write_ref(alias, code, object); });
    reject_pool(3, [&] { values.read_ref(nested, child); });
    reject_pool(3, [&] { values.write_ref(0, item, object); });
    reject_pool(3, [&] { values.write_ref(nested, text, array); });
    reject_pool(3, [&] { values.write_ref(root, target, string); });
    reject_pool(3, [&] { values.write_ref(alias, item, {1, Kind::Null}); });
    for (auto kind : {Kind::ByRef, Kind::Span, Kind::StructAddress, Kind::StackPtr, Kind::I32}) {
        reject_pool(3, [&] { values.write_ref(alias, item, {1, kind}); });
    }
    for (auto kind : {Kind::BoxedStruct, Kind::Exception}) {
        reject_pool(5, [&] { values.write_ref(alias, item, {1, kind}); });
    }
    check(is(alias, item, object) && is(nested, text, string), __LINE__);

    // Two genuine boxes can refer back to each other. Each contains the same
    // array; its two physical slots must be traced exactly once apiece.
    const auto first_box = values.box(nested);
    const auto second_box = values.box(nested);
    const auto first_leaf = values.field_address(first_box, child);
    const auto second_leaf = values.field_address(second_box, child);
    values.write_ref(first_leaf, item, {second_box, Kind::BoxedStruct});
    values.write_ref(second_leaf, item, {first_box, Kind::BoxedStruct});
    reject_pool(3, [&] { values.write_ref(root, target, {first_box, Kind::BoxedStruct}); });
    reject_pool(5, [&] { values.write_ref(first_leaf, item, {second_leaf, Kind::BoxedStruct}); });
    check(is(first_leaf, item, {second_box, Kind::BoxedStruct}) && is(root, target, object), __LINE__);
    std::vector<novaclr::gc::Ref> traced;
    std::set<uint32_t> listeners;
    values.append_roots(first_box, traced, listeners);
    check(traced.size() == 2 && traced[0] == array.bits && traced[1] == array.bits, __LINE__);
    values.write_ref(first_leaf, item, {});
    traced.clear();
    values.append_roots(first_box, traced, listeners);
    check(traced.size() == 1 && traced[0] == array.bits && listeners.empty(), __LINE__);

    Plan wrong = plan;
    wrong.fields[text].type = {Kind::Object};
    wrong.fields.erase(items);
    ValuePool malformed(wrong);
    const auto id = malformed.create(tree.token);
    reject_pool(3, [&] { malformed.read_ref(id, text); });
    reject_pool(3, [&] { malformed.read_ref(id, items); });
    test_arrays(values, storage, layouts, copy, oracle);
}

void test_churn(const Image& image, const Layouts& layouts) {
    Plan plan;
    plan.image = &image;
    ValuePool values(plan);
    const auto& pair = layouts.at("Pair").descriptor();
    const auto& holder = layouts.at("Holder").descriptor();
    const auto inner = holder.fields.at(1).token;
    const auto x = pair.fields.at(0).token;
    const auto source = values.create(holder.token);
    const auto alias = values.field_address(source, inner);
    values.write_i32(alias, x, 17);
    const auto first = values.clone(alias);
    values.write_i32(alias, x, 19);
    uint32_t last = 0;
    size_t clones = 0;
    reject_pool(7, [&] {
        for (; clones < 1000000; ++clones) {
            last = values.clone(alias);
        }
    });
    std::printf("Pair clones before storage limit: %zu\n", clones);
    check(clones >= 400000, __LINE__);
    check(values.read_i32(first, x) == 17 && values.read_i32(last, x) == 19, __LINE__);
    for (size_t i = 0; i < 200000; ++i) {
        const auto same = values.field_address(source, inner);
        check(same == alias, __LINE__);
        values.copy_into(same, i % 2 ? last : first);
    }
    check(values.read_i32(alias, x) == 19, __LINE__);
    values.copy_into(alias, first);
    check(values.read_i32(alias, x) == 17 && values.read_i32(last, x) == 19, __LINE__);
}

void reject(const Image& image, uint32_t token, int32_t status) {
    try {
        ValueLayout::load(image, token);
    } catch (const ParseError& error) {
        if (error.status == status && error.offset < image.bytes.size() && error.reason[0]) {
            return;
        }
        throw;
    }
    std::fprintf(stderr, "Expected %d for 0x%08X\n", status, token);
    std::exit(1);
}

void test_rejections(const Image& image, const Layouts& layouts) {
    const PeView pe(image.bytes);
    const Tables tables(pe);
    reject(image, 0x04000001, 3);
    reject(image, 0x02ffffff, 3);
    size_t unsupported = 0;
    for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
        auto name = tables.string(tables.get(2, rid, 1));
        if (name == "Generic`1" || name == "Inline" || name == "Program") {
            reject(image, 0x02000000u | rid, 5);
            ++unsupported;
        }
    }
    check(unsupported == 3, __LINE__);
    const auto change = [&](uint32_t token, size_t at, size_t width, uint32_t bits, int status) {
        auto bytes = image.bytes;
        for (size_t i = 0; i < width; ++i) {
            bytes.at(at + i) = static_cast<uint8_t>(bits >> (8 * i));
        }
        reject(parse_image(bytes.data(), bytes.size()), token, status);
    };
    const auto& explicit_refs = layouts.at("ExplicitRefs").descriptor();
    const auto ref_rid = explicit_refs.fields.at(1).token & 0xffffff;
    uint32_t row = 1;
    while (tables.get(16, row, 1) != ref_rid) {
        ++row;
    }
    change(explicit_refs.token, tables.offset(16, row, 0), 4, 0, 3);
    change(explicit_refs.token, tables.offset(16, row, 0), 4, 7, 3);
    change(explicit_refs.token, tables.offset(16, row, 0), 4, UINT32_MAX, 7);

    const auto packed = layouts.at("Packed").descriptor().token;
    row = 1;
    while (tables.get(15, row, 2) != (packed & 0xffffff)) {
        ++row;
    }
    change(packed, tables.offset(15, row, 0), 2, 3, 3);
    change(packed, tables.offset(15, row, 1), 4, UINT32_MAX, 7);
    const auto& nested = layouts.at("Nested").descriptor();
    const auto field = nested.fields.at(1).token & 0xffffff;
    const auto blob = tables.blob(tables.get(4, field, 2));
    check(blob.size == 3 && (nested.token & 0xffffff) < 32, __LINE__);
    change(nested.token, blob.offset + 2, 1, (nested.token & 0xffffff) << 2, 3);
    check(ValueLayout::load(image, nested.token).matches(layouts.at("Nested")), __LINE__);
}

}  // namespace

int main(int argc, char** argv) {
    check(argc == 3, __LINE__);
    std::ifstream input(argv[1], std::ios::binary), oracle(argv[2]);
    check(input.good() && oracle.good(), __LINE__);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{input}, {});
    try {
        const auto image = parse_image(bytes.data(), bytes.size());
        const auto layouts = compare(image, oracle);
        test_copies(image, layouts, oracle);
        test_pool(image, layouts, oracle);
        test_field_copies(image, layouts, oracle);
        test_wide_fields(image, layouts, oracle);
        test_reference_fields(image, layouts, oracle);
        test_churn(image, layouts);
        test_rejections(image, layouts);
    } catch (const ParseError& error) {
        std::fprintf(stderr, "ParseError %d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    } catch (const StorageError& error) {
        std::fprintf(stderr, "StorageError %d: %s\n", error.status, error.reason);
        return 1;
    }
    std::puts("Managed value layouts, pool, copies, GC and rejection checks passed");
}
