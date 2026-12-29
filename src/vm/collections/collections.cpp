#include "collections.h"

#include "bcl/net10/corelib.h"
#include "interp/arithmetic.h"
#include "metadata/pe.h"
#include "metadata/tables.h"
#include "vm/semantics/binding.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <iterator>
#include <map>
#include <new>
#include <string_view>

namespace novaclr::vm::collections {
namespace {

enum class Kind { Int, List, Dictionary, String };
enum class Op {
    Arg, Constant, Load, Store, Add, Multiply, Dup, Literal, Jump, Less, Return,
    MakeList, MakeDictionary, Append, Insert, Element, Lookup, Char, Length
};

struct Binding {
    Kind kind;
    std::string_view name;
    std::initializer_list<uint8_t> signature;
    Op op;
};

// The same instance signatures must exist in the assembly's MemberRef and
// the implementation's MethodDef. Generic !0 and !1 are resolved via TypeSpec.
const Binding bindings[] = {
    {Kind::List, ".ctor", {0x20, 1, 1, 8}, Op::MakeList},
    {Kind::Dictionary, ".ctor", {0x20, 1, 1, 8}, Op::MakeDictionary},
    {Kind::List, "Add", {0x20, 1, 1, 0x13, 0}, Op::Append},
    {Kind::Dictionary, "Add", {0x20, 2, 1, 0x13, 0, 0x13, 1}, Op::Insert},
    {Kind::List, "get_Item", {0x20, 1, 0x13, 0, 8}, Op::Element},
    {Kind::Dictionary, "get_Item", {0x20, 1, 0x13, 1, 0x13, 0}, Op::Lookup},
    {Kind::String, "get_Chars", {0x20, 1, 3, 8}, Op::Char},
    {Kind::String, "get_Length", {0x20, 0, 8}, Op::Length}
};

bool matches(const std::vector<uint8_t>& bytes, metadata::FileRange blob,
             const Binding& binding) {
    return blob.size == binding.signature.size() &&
           std::equal(binding.signature.begin(), binding.signature.end(), bytes.data() + blob.offset);
}

Kind collection_type(const metadata::Tables& tables, uint32_t table, uint32_t row) {
    const auto name = tables.string(tables.get(table, row, 1));
    const auto ns = tables.string(tables.get(table, row, 2));
    if (ns == "System.Collections.Generic") {
        if (name == "List`1") {
            return Kind::List;
        }
        if (name == "Dictionary`2") {
            return Kind::Dictionary;
        }
    }
    return ns == "System" && name == "String" ? Kind::String : Kind::Int;
}

bool verify_members(const std::vector<uint8_t>& bytes) {
    const metadata::PeView pe(bytes);
    const metadata::Tables tables(pe);
    std::array<unsigned, std::size(bindings)> found{};
    for (uint32_t type = 1; type <= tables.count(2); ++type) {
        const auto kind = collection_type(tables, 2, type);
        if (kind == Kind::Int) {
            continue;
        }
        const auto end = type == tables.count(2) ? tables.count(6) + 1 : tables.get(2, type + 1, 5);
        for (auto row = tables.get(2, type, 5); row < end; ++row) {
            if ((tables.get(6, row, 2) & 0x17) != 6) {
                continue;  // public instance only
            }
            const auto name = tables.string(tables.get(6, row, 3));
            for (std::size_t i = 0; i < found.size(); ++i) {
                const auto& spec = bindings[i];
                if (spec.kind == kind && spec.name == name &&
                    matches(bytes, tables.blob(tables.get(6, row, 4)), spec)) {
                    ++found[i];
                }
            }
        }
    }
    return std::all_of(found.begin(), found.end(), [](unsigned count) { return count == 1; });
}

uint32_t compressed(const metadata::ByteReader& reader, std::size_t& pos) {
    const auto first = reader.read8(pos++);
    if (first < 128) {
        return first;
    }
    const bool wide = first >= 192;
    uint32_t value = first & (wide ? 31 : 63);
    for (int n = 0; n < (wide ? 3 : 1); ++n) {
        value = value * 256 + reader.read8(pos++);
    }
    if (first >= 224 || value < (wide ? 16384u : 128u)) {
        throw metadata::ParseError{3, pos, "illegal compressed integer"};
    }
    return value;
}

Kind generic_type(const metadata::Tables& tables, const std::vector<uint8_t>& bytes, uint32_t row) {
    const auto blob = tables.blob(tables.get(27, row, 0));
    const metadata::ByteReader reader(bytes, blob);
    auto p = blob.offset;
    if (reader.read8(p++) != 0x15 || reader.read8(p++) != 0x12) {
        return Kind::Int;
    }
    const auto coded = compressed(reader, p);
    const auto type = coded >> 2;
    if ((coded & 3) != 1 || !type || type > tables.count(1)) {
        return Kind::Int;
    }
    const auto kind = collection_type(tables, 1, type);
    const auto scope = tables.get(1, type, 0);
    if ((kind != Kind::List && kind != Kind::Dictionary) || (scope & 3) != 2) {
        return Kind::Int;
    }
    const auto assembly = [&](std::size_t column) { return tables.get(35, scope >> 2, column); };
    constexpr uint8_t key[]{0xb0, 0x3f, 0x5f, 0x7f, 0x11, 0xd5, 0x0a, 0x3a};
    const auto pkt = tables.blob(assembly(5));
    if (tables.string(assembly(6)) != "System.Collections" || assembly(0) != 10 ||
        assembly(1) || assembly(2) || assembly(3) || assembly(4) || assembly(7) ||
        pkt.size != sizeof(key) || !std::equal(std::begin(key), std::end(key), bytes.data() + pkt.offset)) {
        return Kind::Int;
    }
    const auto arity = compressed(reader, p);
    if (arity != (kind == Kind::List ? 1u : 2u)) {
        return Kind::Int;
    }
    for (uint32_t i = 0; i < arity; ++i) {
        if (reader.read8(p++) != 8) {
            return Kind::Int;
        }
    }
    return p == blob.offset + blob.size ? kind : Kind::Int;
}

const Binding* resolve(const metadata::Tables& tables, const std::vector<uint8_t>& bytes,
                       uint32_t token) {
    const auto row = token & 0xffffff;
    if (token >> 24 != 10 || !row || row > tables.count(10)) {
        return nullptr;
    }
    const auto parent = tables.get(10, row, 0);
    Kind kind = Kind::Int;
    if ((parent & 7) == 4) {
        kind = generic_type(tables, bytes, parent >> 3);
    } else if ((parent & 7) == 1 &&
               bcl::net10::is_runtime_ref(tables, parent >> 3, bytes, "System", "String")) {
        kind = Kind::String;
    }
    const auto name = tables.string(tables.get(10, row, 1));
    const auto signature = tables.blob(tables.get(10, row, 2));
    for (const auto& spec : bindings) {
        if (kind == spec.kind && name == spec.name && matches(bytes, signature, spec)) {
            return &spec;
        }
    }
    return nullptr;
}

struct Instruction {
    Op op;
    uint32_t offset;
    uint32_t reg;
    uint32_t operand;
};

struct Literal {
    std::vector<uint16_t> units;
    gc::Handle root{};
};

constexpr uint32_t max_regs = 32;
constexpr uint32_t max_locals = 4;

}  // namespace

Profile::Profile(const std::vector<uint8_t>& bytes) {
    bcl::net10::CoreLib core;
    active_ = core.activate(bytes.data(), bytes.size()) == bcl::net10::Error::None &&
              verify_members(bytes);
}

struct Site::Program {
    explicit Program(gc::Heap& owner) : heap(owner) {}
    ~Program() {
        for (auto& literal : literals) {
            if (literal.root.id) {
                heap.release(literal.root);
            }
        }
    }

    gc::Heap& heap;
    std::vector<Instruction> code;
    std::vector<Literal> literals;
};

Site::~Site() = default;

Site::Site(const Profile& profile, const metadata::Image& image, uint32_t token, gc::Heap& heap)
    : program_(std::make_unique<Program>(heap)) {
    uint32_t offset = 0;
    const auto require = [&](bool ok, const char* why, int32_t status = 3) {
        if (!ok) {
            throw ir::Error{status, token, offset, why};
        }
    };
    require(profile.active(), "inactive collection profile", 5);
    const auto row = token & 0xffffff;
    require(token >> 24 == 6 && row && row <= image.methods.size(), "invalid method");
    const auto& method = image.methods[row - 1];
    const semantics::Bindings context(image);
    std::vector<semantics::Parameter> parameters;
    require(method.signature == "i32(i32)" && method.supported && !method.has_sections &&
            (!method.local_signature || (method.locals_i32 && method.init_locals)) &&
            context.bind_method(method, parameters), "expected static i32(i32)", 5);
    require(method.il_size <= 4096 && method.local_count <= max_locals, "verification limit", 7);
    auto& code = program_->code;
    const metadata::ByteReader il(image.bytes, {method.il_offset, method.il_size});
    const auto stream = metadata::PeView(image.bytes).stream("#US");
    std::map<uint32_t, uint32_t> literal_ids;
    std::map<uint32_t, uint32_t> empty_stacks;
    std::array<Kind, max_regs> types{};
    uint32_t top = 0;
    uint32_t pc = 0;
    const auto byte = [&]() {
        require(pc < method.il_size, "truncated byte");
        return il.read8(method.il_offset + pc++);
    };
    const auto word = [&]() {
        require(method.il_size - pc >= 4, "truncated word");
        const auto value = il.read32(method.il_offset + pc);
        pc += 4;
        return value;
    };
    const auto push = [&](Kind type) {
        require(top < method.max_stack && top < max_regs, "stack overflow");
        types[top++] = type;
    };
    const auto pop = [&](Kind type) {
        require(top && types[top - 1] == type, "operand type or height");
        --top;
    };
    const auto emit = [&](Op op, uint32_t operand = 0) {
        code.push_back({op, offset, top, operand});
    };
    while (pc < method.il_size) {
        offset = pc;
        if (!top) {
            empty_stacks.emplace(pc, static_cast<uint32_t>(code.size()));
        }
        const auto op = byte();
        if (op == 2) {
            emit(Op::Arg);
            push(Kind::Int);
        } else if (op >= 6 && op <= 13) {
            const auto local = (op - 6u) % 4;
            require(local < method.local_count, "local out of range");
            if (op <= 9) {
                emit(Op::Load, local);
                push(Kind::Int);
            } else {
                pop(Kind::Int);
                emit(Op::Store, local);
            }
        } else if (op >= 0x15 && op <= 0x20) {
            uint32_t value = op - 0x16u;
            if (op == 0x20) {
                value = word();
            } else if (op == 0x1f) {
                value = byte();
                if (value >= 128) {
                    value |= 0xffffff00u;
                }
            }
            emit(Op::Constant, value);
            push(Kind::Int);
        } else if (op == 0x25) {
            require(top > 0, "empty dup");
            emit(Op::Dup, top - 1);
            push(types[top - 1]);
        } else if (op == 0x72) {
            const auto id = word();
            const auto index = id & 0xffffff;
            require(id >> 24 == 0x70 && index && index < stream.size, "invalid literal token");
            auto entry = literal_ids.emplace(id, static_cast<uint32_t>(literal_ids.size()));
            if (entry.second) {
                require(literal_ids.size() <= 32, "literal count limit", 7);
                const metadata::ByteReader us(image.bytes, stream);
                auto pos = stream.offset + index;
                const auto length = compressed(us, pos);
                us.require(pos, length, "truncated literal");
                require((length & 1) && us.read8(pos + length - 1) <= 1, "invalid UTF-16 literal");
                require(length <= 8193, "literal length limit", 7);
                auto& units = program_->literals.emplace_back().units;
                for (uint32_t i = 0; i < length / 2; ++i) {
                    units.push_back(us.read16(pos + i * 2));
                }
            }
            emit(Op::Literal, entry.first->second);
            push(Kind::String);
        } else if (op == 0x73 || op == 0x6f || op == 0x28) {
            const auto* spec = resolve(context.tables(), image.bytes, word());
            require(spec != nullptr, "unbound collection member", 5);
            const bool ctor = spec->op == Op::MakeList || spec->op == Op::MakeDictionary;
            require(ctor ? op == 0x73 : op == 0x6f || (op == 0x28 && spec->kind == Kind::String),
                    "invalid call kind");
            if (spec->op == Op::Insert) {
                pop(Kind::Int);
            }
            if (spec->op != Op::Length) {
                pop(Kind::Int);
            }
            if (!ctor) {
                pop(spec->kind);
            }
            emit(spec->op);
            if (ctor) {
                push(spec->kind);
            } else if (spec->op != Op::Append && spec->op != Op::Insert) {
                push(Kind::Int);
            }
        } else if (op == 0x2b || op == 0x32) {
            if (op == 0x32) {
                pop(Kind::Int);
                pop(Kind::Int);
            }
            require(!top, "nonempty branch stack", 5);
            const int delta = byte();
            const auto target = static_cast<int>(pc) + (delta < 128 ? delta : delta - 256);
            require(target >= 0, "invalid branch");
            emit(op == 0x2b ? Op::Jump : Op::Less, static_cast<uint32_t>(target));
        } else if (op == 0x58 || op == 0x5a) {
            pop(Kind::Int);
            pop(Kind::Int);
            emit(op == 0x58 ? Op::Add : Op::Multiply);
            push(Kind::Int);
        } else if (op == 0x2a) {
            pop(Kind::Int);
            require(!top && pc == method.il_size, "invalid return");
            emit(Op::Return);
        } else {
            require(false, "unsupported collection IL", 5);
        }
    }
    require(!code.empty() && code.back().op == Op::Return, "missing return");
    for (auto& ins : code) {
        if (ins.op == Op::Jump || ins.op == Op::Less) {
            offset = ins.offset;
            const auto target = empty_stacks.find(ins.operand);
            require(target != empty_stacks.end(), "invalid branch target");
            ins.operand = target->second;
        }
    }
}

namespace {

// VM payloads are independent of the implementation DLL's object layout.
// Lists store an array at +0 and count at +8. Dictionaries use buckets at +0,
// triples (key, value, previous one-based link) at +8 and count at +16.
struct Access {
    gc::Heap& heap;
    Result& result;

    void check(bool ok) const {
        if (!ok) {
            throw ir::Error{6, 0, result.il_offset, "invalid collection storage"};
        }
    }
    void require(bool ok, const char* why, int32_t status = 6) const {
        if (!ok) {
            throw ir::Error{status, 0, result.il_offset, why};
        }
    }
    gc::Ref allocated(gc::Ref ref, uint32_t size) {
        require(ref != 0, "allocation failed", 7);
        ++result.allocations;
        result.payload_bytes += size;
        return ref;
    }
    gc::Ref array(uint32_t count) {
        return allocated(heap.allocate_i32_array(count), count * 4);
    }
    int32_t read(gc::Ref owner, uint32_t slot) const {
        int32_t value = 0;
        check(heap.read_i32(owner, slot * 4, value));
        return value;
    }
    void write(gc::Ref owner, uint32_t slot, int32_t value) {
        check(heap.write_i32(owner, slot * 4, value));
    }
    gc::Ref child(gc::Ref owner, uint32_t offset) const {
        gc::Ref ref = 0;
        check(heap.read_ref(owner, offset, ref));
        return ref;
    }
    uint32_t length(gc::Ref ref) const {
        uint32_t count = 0;
        check(heap.i32_array_length(ref, count));
        return count;
    }
    int32_t list(gc::Ref owner, bool append, int32_t operand) {
        const auto items = child(owner, 0);
        const int32_t size = read(owner, 2);
        if (!append) {
            require(operand >= 0 && operand < size, "System.ArgumentOutOfRangeException");
            return read(items, static_cast<uint32_t>(operand));
        }
        require(static_cast<uint32_t>(size) < length(items), "list growth unsupported", 5);
        write(items, static_cast<uint32_t>(size), operand);
        write(owner, 2, size + 1);
        ++result.additions;
        return 0;
    }
    int32_t dictionary(gc::Ref owner, int32_t key, bool insert, int32_t value) {
        const auto buckets = child(owner, 0);
        const auto entries = child(owner, 8);
        const auto capacity = length(buckets);
        check(capacity > 0);
        const auto bucket = static_cast<uint32_t>(key) % capacity;
        const auto count = static_cast<uint32_t>(read(owner, 4));
        const auto head = read(buckets, bucket);
        int32_t link = head;
        for (uint32_t n = 0; link != 0; ++n) {
            check(n < count && link > 0 && static_cast<uint32_t>(link) <= count);
            const uint32_t slot = static_cast<uint32_t>(link - 1) * 3;
            if (read(entries, slot) == key) {
                require(!insert, "System.ArgumentException");
                return read(entries, slot + 1);
            }
            link = read(entries, slot + 2);
        }
        require(insert, "System.Collections.Generic.KeyNotFoundException");
        require(count < capacity, "dictionary growth unsupported", 5);
        write(entries, count * 3, key);
        write(entries, count * 3 + 1, value);
        write(entries, count * 3 + 2, head);
        write(buckets, bucket, static_cast<int32_t>(count + 1));
        write(owner, 4, static_cast<int32_t>(count + 1));
        ++result.additions;
        return 0;
    }
};

}  // namespace

Result Site::invoke(int32_t argument, uint32_t budget) {
    auto& heap = program_->heap;
    Result out;
    Access access{heap, out};
    try {
        gc::Frame frame(heap, max_regs);
        std::array<int32_t, max_regs> values{};
        std::array<gc::Ref, max_regs> refs{};
        std::array<int32_t, max_locals> locals{};
        const auto root = [&](uint32_t r, gc::Ref object) {
            access.check(frame.set(r, object));
            refs[r] = object;
        };
        std::size_t pc = 0;
        while (pc < program_->code.size()) {
            const auto& ins = program_->code[pc++];
            out.il_offset = ins.offset;
            access.require(out.steps < budget, "instruction limit", 7);
            ++out.steps;
            const uint32_t r = ins.reg;
            const uint32_t arg = ins.operand;
            switch (ins.op) {
            case Op::Arg: values[r] = argument; break;
            case Op::Constant: values[r] = interp::signed_bits(arg); break;
            case Op::Load: values[r] = locals[arg]; break;
            case Op::Store: locals[arg] = values[r]; break;
            case Op::Add:
            case Op::Multiply: {
                const auto a = static_cast<uint32_t>(values[r]);
                const auto b = static_cast<uint32_t>(values[r + 1]);
                values[r] = interp::signed_bits(ins.op == Op::Add ? a + b : a * b);
                break;
            }
            case Op::Dup:
                root(r, refs[arg]);
                values[r] = values[arg];
                break;
            case Op::Jump: pc = arg; break;
            case Op::Less:
                if (values[r] < values[r + 1]) {
                    pc = arg;
                }
                break;
            case Op::MakeList:
            case Op::MakeDictionary: {
                const auto count = static_cast<uint32_t>(values[r]);
                access.require(count > 0 && count <= 4096, "unsupported collection capacity", 5);
                const bool list = ins.op == Op::MakeList;
                const uint32_t size = list ? 16 : 24;
                const uint32_t footprint = size + count * (list ? 4 : 16);
                access.require(out.payload_bytes <= 1024 * 1024 - footprint,
                               "invocation allocation limit", 7);
                const auto owner = list ? heap.allocate(size, {0}) : heap.allocate(size, {0, 8});
                root(r, access.allocated(owner, size));
                access.check(heap.write_ref(owner, 0, access.array(count)));
                if (!list) {
                    access.check(heap.write_ref(owner, 8, access.array(count * 3)));
                }
                break;
            }
            case Op::Append:
            case Op::Element:
                values[r] = access.list(refs[r], ins.op == Op::Append, values[r + 1]);
                root(r, 0);
                break;
            case Op::Insert:
            case Op::Lookup: {
                const bool insert = ins.op == Op::Insert;
                values[r] = access.dictionary(refs[r], values[r + 1], insert,
                                              insert ? values[r + 2] : 0);
                root(r, 0);
                break;
            }
            case Op::Literal: {
                auto& literal = program_->literals[arg];
                gc::Ref ref = 0;
                if (literal.root.id) {
                    access.check(heap.resolve(literal.root, ref));
                } else {
                    // One zero-extended UTF-16 code unit per scalar GC slot.
                    const auto count = static_cast<uint32_t>(literal.units.size());
                    access.require(out.payload_bytes <= 1024 * 1024 - count * 4,
                                   "invocation allocation limit", 7);
                    ref = access.array(count);
                    root(r, ref);
                    for (uint32_t i = 0; i < literal.units.size(); ++i) {
                        access.write(ref, i, literal.units[i]);
                    }
                    literal.root = heap.retain(ref, gc::RootKind::Static);
                    access.check(literal.root.id != 0);
                }
                root(r, ref);
                break;
            }
            case Op::Char: {
                const auto index = static_cast<uint32_t>(values[r + 1]);
                access.require(index < access.length(refs[r]), "System.IndexOutOfRangeException");
                values[r] = access.read(refs[r], index);
                ++out.char_reads;
                root(r, 0);
                break;
            }
            case Op::Length:
                values[r] = static_cast<int32_t>(access.length(refs[r]));
                root(r, 0);
                break;
            case Op::Return:
                out.value = values[r];
                return out;
            }
        }
        access.check(false);
    } catch (const ir::Error& error) {
        out.status = error.status;
        out.reason = error.reason;
    } catch (const std::bad_alloc&) {
        out.status = 7;
        out.reason = "allocation failed";
    }
    return out;
}

}  // namespace novaclr::vm::collections
