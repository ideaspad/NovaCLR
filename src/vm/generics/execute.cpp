#include "vm/generics/execute.h"

#include "interp/execute.h"
#include "ir/program.h"
#include "metadata/tables.h"

#include <array>
#include <atomic>
#include <cstring>
#include <map>
#include <new>
#include <utility>

namespace novaclr::vm::generics {
namespace {

constexpr uint32_t type_def = 2;
constexpr uint32_t member_ref = 10;
constexpr uint32_t type_spec = 27;
constexpr uint32_t generic_param = 42;
constexpr uint32_t method_spec = 43;
constexpr uint32_t constraint = 44;
constexpr uint32_t max_arity = 8;
constexpr uint32_t max_parameters = 16;

void require(bool valid, int32_t status, const char* reason, uint32_t il_offset = 0) {
    if (!valid) {
        throw ir::Error{status, 0, il_offset, reason};
    }
}

// Supported signatures have only single-byte counts and variable numbers.
class Signature {
public:
    Signature(const metadata::Image& image, metadata::FileRange range)
        : reader_(image.bytes, range), offset_(range.offset), end_(range.offset + range.size) {}

    uint8_t read() { return reader_.read8(offset_++); }
    bool done() const { return offset_ == end_; }

    Type argument() {
        switch (read()) {
        case 0x08: return Type::I32;
        case 0x1c: return Type::Object;
        case 0x1d:
            require(read() == 0x08, 5, "unsupported array element type");
            return Type::I32Array;
        default: throw ir::Error{5, 0, 0, "unsupported MethodSpec argument"};
        }
    }

    uint32_t type_definition() {
        const uint8_t first = read();
        require(first < 0xe0, 3, "invalid generic owner token");
        const int more = first < 0x80 ? 0 : (first < 0xc0 ? 1 : 3);
        uint32_t coded = first & (more == 0 ? 0x7f : (more == 1 ? 0x3f : 0x1f));
        for (int i = 0; i < more; ++i) {
            coded = (coded << 8) | read();
        }
        require((more != 1 || coded >= 0x80) && (more != 3 || coded >= 0x4000),
                3, "noncanonical generic owner token");
        require((coded & 3) == 0, 5, "generic owner must be a local TypeDef");
        return coded >> 2;
    }

    // Open codes: zero is Int32, 1..8 are !!n and 9..16 are !n.
    uint8_t variable(uint32_t arity, uint32_t type_arity) {
        const uint8_t tag = read();
        if (tag == 0x08) {
            return 0;
        }
        require(tag == 0x1e || tag == 0x13, 5, "expected generic variable or Int32");
        const uint8_t index = read();
        require(index < (tag == 0x1e ? arity : type_arity), 3, "generic variable out of range");
        return static_cast<uint8_t>(index + 1 + (tag == 0x13 ? max_arity : 0));
    }

private:
    metadata::ByteReader reader_;
    size_t offset_;
    size_t end_;
};

struct Body {
    ir::Program program;
    semantics::GenericDefinition definition{};
    std::vector<uint8_t> parameters;
    uint8_t result = 0;
    uint32_t class_mask = 0;
};

// The scalar verifier checks IL, register indexes, all reachable stack heights,
// control transfers and MaxStack. We additionally enforce the *open* types and
// forbid operations that could observe or forge a reference slot number.
void verify_types(const Body& body, const uint8_t* il) {
    using ir::Op;
    const auto& function = body.program.functions.front();
    require(body.program.owns_frame(0) && ir::is_valid_frame(function) &&
            body.parameters.size() == function.frame.argument_count,
            6, "inconsistent generic frame");
    std::vector<uint8_t> types(function.frame.register_count());
    for (const auto& block : function.blocks) {
        require(block.entry_height == 0, 5, "nonempty generic block entry",
                function.code[block.begin].il_offset);
        for (size_t i = 0; i < body.parameters.size(); ++i) {
            types[i] = body.parameters[i];
        }
        for (uint32_t i = block.begin; i < block.end; ++i) {
            const auto& ins = function.code[i];
            switch (ins.op) {
            case Op::Nop:
                // conv.i4 and conv.u4 are scalar Nops but cannot consume !!T.
                require(il[ins.il_offset] == 0 || il[ins.il_offset] == 0x26,
                        5, "unsupported generic conversion", ins.il_offset);
                break;
            case Op::Move:
                if (ins.dst < body.parameters.size()) {
                    require(types[ins.a] == body.parameters[ins.dst], 3,
                            "generic argument assignment mismatch", ins.il_offset);
                }
                types[ins.dst] = types[ins.a];
                break;
            case Op::Const:
                types[ins.dst] = 0;
                break;
            case Op::Br:
                break;
            case Op::BrFalse:
            case Op::BrTrue:
                require(types[ins.a] == 0, 3, "expected Int32 condition", ins.il_offset);
                break;
            case Op::Ret:
                require(types[ins.a] == body.result, 3, "generic return type mismatch", ins.il_offset);
                break;
            default:
                throw ir::Error{5, 0, ins.il_offset, "unsupported generic operation"};
            }
        }
    }
}

uint32_t declaring_type(const metadata::Tables& tables, uint32_t method_rid) {
    uint32_t lo = 1;
    uint32_t hi = tables.count(type_def) + 1;
    while (lo + 1 < hi) {
        const uint32_t mid = lo + (hi - lo) / 2;
        if (tables.get(type_def, mid, 5) <= method_rid) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return lo;
}

struct Target {
    const metadata::Method* method = nullptr;
    std::vector<semantics::Identity> type_arguments;
};

Target lookup(const metadata::Image& image, const metadata::Tables& tables, uint32_t coded) {
    const uint32_t row = coded >> 1;
    if (!(coded & 1)) {
        return {&image.methods[row - 1], {}};
    }
    // MemberRefParent -> TypeSpec -> GENERICINST CLASS TypeDef. Resolve
    // the name AND open signature only within that definition's method list.
    const uint32_t parent = tables.get(member_ref, row, 0);
    require((parent & 7) == 4, 5, "expected constructed declaring type");
    Signature owner(image, tables.blob(tables.get(type_spec, parent >> 3, 0)));
    require(owner.read() == 0x15 && owner.read() == 0x12, 5, "expected constructed class");
    const uint32_t type = owner.type_definition();
    require(type > 1 && type <= tables.count(type_def), 3, "invalid generic TypeDef");
    const uint32_t count = owner.read();
    require(count > 0 && count <= max_arity, 3, "invalid type argument count");
    Target target;
    for (uint32_t i = 0; i < count; ++i) {
        target.type_arguments.push_back(static_cast<uint8_t>(owner.argument()));
    }
    require(owner.done(), 3, "trailing TypeSpec bytes");
    const auto name = tables.string(tables.get(member_ref, row, 1));
    const auto blob = tables.blob(tables.get(member_ref, row, 2));
    const uint32_t end = type == tables.count(type_def) ? static_cast<uint32_t>(image.methods.size()) + 1
                                                       : tables.get(type_def, type + 1, 5);
    for (uint32_t i = tables.get(type_def, type, 5); i < end; ++i) {
        const auto& method = image.methods[i - 1];
        if (method.name == name && method.signature_size == blob.size &&
            std::memcmp(image.bytes.data() + method.signature_offset,
                        image.bytes.data() + blob.offset, blob.size) == 0) {
            require(!target.method, 4, "ambiguous generic member");
            target.method = &method;
        }
    }
    require(target.method, 4, "generic member not found");
    return target;
}

Body verify(const metadata::Image& image, const metadata::Tables& tables,
            const metadata::Method& method, uint32_t type_arity) {
    require((method.flags & 0x10) && method.calling_convention == 0x10 &&
            !(method.impl_flags & 0x20) && method.name != ".cctor" && method.name != ".ctor" &&
            method.il_size && !method.has_sections && !method.local_count,
            5, "expected static managed generic leaf without EH or locals");
    require(method.parameter_count <= max_parameters && method.il_size <= 4096,
            7, "generic signature or body limit");
    const uint32_t rid = method.token & 0xffffff;
    const uint32_t owner = declaring_type(tables, rid);
    for (const auto& other : image.methods) {
        if (other.name == ".cctor") {
            const auto type = declaring_type(tables, other.token & 0xffffff);
            require(type != owner && type != 1, 5, "initializer required");
        }
    }

    Body body;
    Signature declaration(image, {method.signature_offset, method.signature_size});
    require(declaration.read() == 0x10, 3, "generic calling convention mismatch");
    const uint32_t arity = declaration.read();
    require(arity && arity <= max_arity, 5, "unsupported generic arity");
    require(declaration.read() == method.parameter_count, 3, "parameter count mismatch");
    body.result = declaration.variable(arity, type_arity);
    for (uint32_t i = 0; i < method.parameter_count; ++i) {
        body.parameters.push_back(declaration.variable(arity, type_arity));
    }
    require(declaration.done(), 3, "trailing generic declaration");

    const uint32_t method_owner = (rid << 1) | 1;
    uint32_t count = 0;
    uint32_t type_count = 0;
    for (uint32_t i = 1; i <= tables.count(generic_param); ++i) {
        const uint32_t parent = tables.get(generic_param, i, 2);
        const bool on_type = parent == (owner << 1);
        if (!on_type && parent != method_owner) {
            continue;
        }
        const uint32_t flags = tables.get(generic_param, i, 1);
        require(flags == 0 || flags == 4, 5, "unsupported generic constraint flags");
        uint32_t& index = on_type ? type_count : count;
        require(index < (on_type ? type_arity : arity) && tables.get(generic_param, i, 0) == index,
                3, "invalid parameter order");
        if (flags == 4) {
            body.class_mask |= 1u << (index + (on_type ? max_arity : 0));
        }
        ++index;
    }
    require(count == arity && type_count == type_arity, 3, "generic declaration arity mismatch");
    for (uint32_t i = 1; i <= tables.count(constraint); ++i) {
        const uint32_t parameter = tables.get(constraint, i, 0);
        const uint32_t parent = tables.get(generic_param, parameter, 2);
        require(parent != method_owner && parent != (owner << 1), 5, "explicit type constraints unsupported");
    }
    body.definition = {0x02000000u | owner, method.token, type_arity, arity, method.signature_offset,
                       body.class_mask + 1u, method.body_offset};

    // Lower against the original MethodDef so frame owners and IL offsets
    // remain stable through both type verification and execution.
    body.program = ir::compile_generic_leaf(image, method);
    require(body.program.functions.size() == 1, 5, "expected a single generic leaf");
    verify_types(body, image.bytes.data() + method.il_offset);
    return body;
}

Type resolve(const semantics::Instance& instance, uint8_t variable) {
    if (variable > max_arity) {
        return static_cast<Type>(instance.type_arguments[variable - max_arity - 1]);
    }
    return variable ? static_cast<Type>(instance.method_arguments[variable - 1]) : Type::I32;
}

// Type arguments precede method arguments. Each MethodDef fixes both
// lengths, so its token plus up to 16 two-bit types fits without collisions.
semantics::Instance close(const Body& body, Signature& spec, std::vector<semantics::Identity> types) {
    require(spec.read() == 0x0a, 3, "invalid MethodSpec header");
    require(spec.read() == body.definition.method_arity, 3, "MethodSpec arity mismatch");
    require(types.size() == body.definition.type_arity, 3, "TypeSpec arity mismatch");
    semantics::Instance result{body.definition, std::move(types), {}, semantics::Sharing::Dedicated, 0};
    uint64_t dictionary = body.definition.method;
    const auto bind = [&](Type actual, uint32_t i) {
        require(actual != Type::I32 || !(body.class_mask & (1u << i)), 3,
                "reference constraint violated");
        if (actual != Type::I32) {
            result.sharing = semantics::Sharing::Dictionary;
        }
        dictionary = (dictionary << 2) | static_cast<uint8_t>(actual);
    };
    for (uint32_t i = 0; i < body.definition.type_arity; ++i) {
        bind(static_cast<Type>(result.type_arguments[i]), max_arity + i);
    }
    for (uint32_t i = 0; i < body.definition.method_arity; ++i) {
        const Type actual = spec.argument();
        bind(actual, i);
        result.method_arguments.push_back(static_cast<uint8_t>(actual));
    }
    require(spec.done(), 3, "trailing MethodSpec bytes");
    if (result.sharing == semantics::Sharing::Dictionary) {
        result.dictionary = dictionary;
    }
    // There are no EH clauses. Each bit identifies a rooted argument slot.
    result.definition.eh_and_roots <<= max_parameters;
    for (size_t i = 0; i < body.parameters.size(); ++i) {
        const auto variable = body.parameters[i];
        if (resolve(result, variable) != Type::I32) {
            result.definition.eh_and_roots |= uint64_t{1} << i;
        }
    }
    return result;
}

uint64_t session_id() {
    static std::atomic<uint64_t> next{1};
    uint64_t id = next.load(std::memory_order_relaxed);
    while (id && !next.compare_exchange_weak(id, id + 1, std::memory_order_relaxed)) {
    }
    return id;
}

}  // namespace

struct Session::State {
    struct Cached {
        const Body* body;
        const semantics::Instance* instance;
    };
    const metadata::Image& image;
    gc::Heap& heap;
    metadata::Tables tables;
    semantics::InstanceTable instances;
    std::map<uint32_t, Body> bodies;
    std::map<uint32_t, Cached> calls;
    const uint64_t id = session_id();

    State(const metadata::Image& source, gc::Heap& owner)
        : image(source), heap(owner), tables(metadata::PeView(source.bytes)) {}
};

Session::Session(const metadata::Image& image, gc::Heap& heap)
    : state_(std::make_unique<State>(image, heap)) {}

Session::~Session() = default;

size_t Session::instance_count() const {
    return state_->instances.size();
}

Result Session::invoke_cached(Call call, const std::vector<Value>& arguments, uint64_t budget, bool stress) {
    if (!call.session || call.session != state_->id || !state_->calls.count(call.method_spec)) {
        Result invalid;
        invalid.status = 2;
        invalid.reason = "foreign or stale generic call";
        return invalid;
    }
    return invoke(call.method_spec, arguments, budget, stress);
}

Result Session::invoke(uint32_t token, const std::vector<Value>& arguments, uint64_t budget, bool stress) {
    State& state = *state_;
    Result result;
    try {
        const uint32_t rid = token & 0xffffff;
        require((token >> 24) == method_spec && rid && rid <= state.tables.count(method_spec),
                2, "invalid MethodSpec token");
        require(state.id, 7, "generic session ID exhausted");
        const auto cached = state.calls.find(token);
        const Body* plan = nullptr;
        const semantics::Instance* instance = nullptr;
        semantics::Instance pending{};
        if (cached != state.calls.end()) {
            plan = cached->second.body;
            instance = cached->second.instance;
        } else {
            require(state.calls.size() < 4096, 7, "generic call cache limit");
            Target target = lookup(state.image, state.tables, state.tables.get(method_spec, rid, 0));
            const auto& method = *target.method;
            result.method_token = method.token;
            auto it = state.bodies.find(method.token);
            if (it == state.bodies.end()) {
                require(state.bodies.size() < 128, 7, "generic plan limit");
                Body body = verify(state.image, state.tables, method,
                                   static_cast<uint32_t>(target.type_arguments.size()));
                it = state.bodies.emplace(method.token, std::move(body)).first;
            }
            plan = &it->second;
            Signature spec(state.image, state.tables.blob(state.tables.get(method_spec, rid, 1)));
            pending = close(*plan, spec, std::move(target.type_arguments));
        }
        const Body& body = *plan;
        const auto& method = *body.program.functions.front().method;
        result.method_token = method.token;
        const auto& candidate = instance ? *instance : pending;
        require(arguments.size() == body.parameters.size(), 2, "invalid argument count");

        // A reference register contains an index, never a truncated gc::Ref.
        // All source slots stay rooted until the result is handed to the caller.
        std::array<int32_t, max_parameters> slots{};
        gc::Frame roots(state.heap, arguments.size(), candidate.definition.eh_and_roots,
                        candidate.definition.eh_and_roots);
        for (size_t i = 0; i < arguments.size(); ++i) {
            const auto& arg = arguments[i];
            require(arg.type == resolve(candidate, body.parameters[i]), 2, "argument type mismatch");
            if (arg.type == Type::I32) {
                require(!arg.reference, 2, "unexpected reference payload");
                slots[i] = arg.scalar;
                continue;
            }
            uint32_t length = 0;
            require(!arg.scalar && roots.set(i, arg.reference) &&
                    (arg.type != Type::I32Array || !arg.reference ||
                     state.heap.i32_array_length(arg.reference, length)), 2, "invalid reference argument");
            slots[i] = static_cast<int32_t>(i);
        }
        if (!instance) {
            instance = state.instances.intern(candidate);
            require(instance != nullptr, 5, "unresolved generic instance");
            state.calls.emplace(token, State::Cached{plan, instance});
        }
        if (stress) {
            require(state.heap.collect(), 8, "generic collection unavailable");
        }
        interp::Options options;
        options.budget = budget;
        const auto execution = interp::execute(body.program, slots.data(), method.parameter_count, options);
        result.steps = execution.steps;
        require(!execution.status, execution.status, execution.reason, execution.il_offset);
        const Type type = resolve(*instance, body.result);
        if (type == Type::I32) {
            result.value.scalar = execution.value;
        } else {
            const size_t index = static_cast<size_t>(execution.value);
            require(index < arguments.size() && arguments[index].type == type,
                    6, "invalid return reference slot");
            result.value = arguments[index];
        }
        result.instance = instance;
        result.call = {state.id, token};
    } catch (const ir::Error& error) {
        result.status = error.status;
        result.reason = error.reason;
        result.il_offset = error.il_offset;
    } catch (const metadata::ParseError& error) {
        result.status = error.status;
        result.reason = error.reason;
    } catch (const std::bad_alloc&) {
        result.status = 7;
        result.reason = "generic allocation failed";
    }
    return result;
}

}  // namespace novaclr::vm::generics
