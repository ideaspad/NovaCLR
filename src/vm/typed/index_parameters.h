#ifndef NOVACLR_VM_TYPED_INDEX_PARAMETERS_H
#define NOVACLR_VM_TYPED_INDEX_PARAMETERS_H

#include "metadata/type_spec.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/bind_extension.h"
#include "vm/typed/linked_array_empty.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

// PropertyInfo.GetIndexParameters is abstract. Bind to the registered
// RuntimePropertyInfo.GetIndexParameters override and execute its original
// CoreLib IL graph (GetIndexParametersSpan, accessor lookup, parameter cloning,
// Array.Empty<ParameterInfo>, ReadOnlySpan<ParameterInfo>.ToArray and
// Buffer.Memmove<ParameterInfo>), keeping only metadata queries and memory
// intrinsics at the VM service boundary.
class IndexParameterInvocation final {
public:
    enum class Request {
        PropertyCache,
        StorePropertyCache,
        PropertyAccessor,
        MethodCache,
        StoreMethodCache,
        MethodParameters,
        EmptyArray,
        StoreEmptyArray,
        NewArray,
        ArrayLength,
        ArrayGet,
        ArraySet,
        CopyArray,
        ParamName,
        ParamType,
        ParamPosition,
        ParamFlags,
        ParamToken,
        CommitParameter,
    };

    struct Draft {
        uint64_t property = 0;
        uint32_t source_param = 0;
        uint32_t type = 0;
        uint32_t position = 0;
        uint32_t flags = 0;
        uint32_t token = 0;
        bool has_name = false;
    };

    IndexParameterInvocation(const Module& core, const Method& slot) : core_(core) {
        require(slot.type == "System.Reflection.PropertyInfo" && slot.name == "GetIndexParameters" &&
                (slot.flags & 0x457u) == 0x446u && !slot.rva && !slot.il_size &&
                slot.calling_convention == 0x20 && !slot.parameter_count);
        Shape sig(core, {slot.signature_offset, slot.signature_size});
        uint32_t param_type = 0;
        require(sig.take({0x20, 0, 0x1d, 0x12}) && sig.type_def(param_type) &&
                named(param_type, "System.Reflection", "ParameterInfo") && sig.end());
        parameter_type_ = param_type;
        require(!core.classes.at(parameter_type_).value_type, "invalid ParameterInfo type");
        runtime_parameter_ = find_type("System.Reflection", "RuntimeParameterInfo");
        runtime_property_ = find_type("System.Reflection", "RuntimePropertyInfo");
        method_base_ = find_type("System.Reflection", "MethodBase");
        runtime_method_ = find_type("System.Reflection", "RuntimeMethodInfo");
        runtime_type_ = find_type("System", "RuntimeType");
        span_type_ = find_type("System", "ReadOnlySpan`1");
        array_type_ = find_type("System", "Array");

        const auto empty_token = find_method("System.Array", "Empty", {0x10, 1, 0, 0x1d, 0x1e, 0});
        empty_indices_ = std::make_unique<LinkedArrayEmpty>(
            core, empty_token, array_type_, Kind::ObjectArray,
            local_vector_identity(parameter_type_), &core.image, parameter_type_);
        empty_load_field_ = empty_indices_->entry().code.at(0).operand;
        empty_store_field_ = empty_indices_->initializer().code.at(2).operand;
        empty_init_token_ = empty_indices_->initializer().method->token;
        bind_body(empty_init_token_, *empty_indices_->initializer().method, 1);

        const auto& root = override_method(slot, "System.Reflection.RuntimePropertyInfo");
        key_ = root.token;
        bind(key_, 1);
        require(bodies_.count(key_) && bodies_.at(key_).service == Service::Body);
    }

    const Image& image() const { return core_.image; }
    const Method& entry() const { return *bodies_.at(key_).method; }
    size_t bytes() const { return bytes_; }
    size_t depth() const { return depth_; }

    template<class Value, class Tick, class Event, class Read>
    Value execute(Value receiver, const std::vector<Value>&, Tick tick, Event event, Read read) const {
        enum class Tag {
            Word, Null, Property, Method, Parameter, Draft, Array, Span, Element,
            Address, Signature, Type, Name, Scope
        };
        struct Cell {
            uint64_t bits;
            Tag tag;
            uint32_t length;
            Cell(uint64_t b = 0, Tag t = Tag::Word, uint32_t l = 0) : bits(b), tag(t), length(l) {}
        };
        struct DraftState {
            uint64_t member = 0;
            uint64_t original_member = 0;
            uint32_t name_param = 0;
            uint32_t type = 0;
            uint32_t position = 0;
            uint32_t flags = 0;
            uint32_t token = 0;
            uint32_t scope_param = 0;
            uint32_t signature = 0;
            bool member_set = false;
            bool name_set = false;
            bool name_cached = false;
            bool type_set = false;
            bool position_set = false;
            bool flags_set = false;
            bool token_set = false;
            bool scope_set = false;
        };

        const auto reject = [](bool ok) {
            if (!ok) throw StorageError{5, "unsupported index parameter instruction"};
        };
        const auto& t = core_.tables;
        constexpr size_t width = 16;
        std::vector<Cell> registers(width * (depth_ + 3));
        std::vector<DraftState> drafts;
        uint64_t active_accessor = 0;
        bool active_is_setter = false;

        const auto address = [](size_t slot) { return Cell{slot + 1, Tag::Address, 0}; };
        const auto reference = [&](Cell value) -> Cell& {
            reject(value.tag == Tag::Address && value.bits && value.bits <= registers.size());
            return registers.at(static_cast<size_t>(value.bits) - 1);
        };
        const auto dereference = [&](Cell value) {
            return value.tag == Tag::Address ? reference(value) : value;
        };

        const auto field_info = [&](uint32_t token, uint32_t& owner, std::string_view& name, bool shared) {
            if (token >> 24 == 10) {
                const auto it = fields_.find(token);
                reject(it != fields_.end());
                token = it->second;
            }
            const auto rid = row(token);
            reject((token >> 24) == 4 && rid && rid <= t.count(4) &&
                   ((t.get(4, rid, 0) & 0x10u) != 0) == shared);
            owner = core_.owners.at(token);
            name = t.string(t.get(4, rid, 1));
        };

        const auto load_field = [&](uint32_t token, Cell self) -> Cell {
            uint32_t owner = 0;
            std::string_view name;
            field_info(token, owner, name, false);
            const auto item = dereference(self);
            if (item.tag == Tag::Property && owner == runtime_property_) {
                if (name == "m_parameters") {
                    const auto id = read(Request::PropertyCache, item.bits, 0, 0, nullptr);
                    return id ? Cell{id, Tag::Array, 0} : Cell{0, Tag::Null, 0};
                }
                if (name == "m_getterMethod" || name == "m_setterMethod") {
                    const bool setter = name == "m_setterMethod";
                    const auto id = read(Request::PropertyAccessor, item.bits, setter ? 1u : 0u, 0, nullptr);
                    if (id) {
                        active_accessor = id;
                        active_is_setter = setter;
                    }
                    return id ? Cell{id, Tag::Method, 0} : Cell{0, Tag::Null, 0};
                }
                if (name == "m_signature") return {1, Tag::Signature, 0};
            }
            if (item.tag == Tag::Method && owner == runtime_method_) {
                if (name == "m_parameters") {
                    const auto id = read(Request::MethodCache, item.bits, 0, 0, nullptr);
                    return id ? Cell{id, Tag::Array, 0} : Cell{0, Tag::Null, 0};
                }
                if (name == "m_signature") return {2, Tag::Signature, 0};
            }
            if (item.tag == Tag::Span && owner == span_type_) {
                if (name == "_length") return {item.length, Tag::Word, 0};
                if (name == "_reference") return {item.bits, Tag::Element, 0};
            }
            if (item.tag == Tag::Parameter) {
                if (owner == runtime_parameter_) {
                    if (name == "m_nameIsCached") return {1, Tag::Word, 0};
                    if (name == "m_tkParamDef") {
                        return {read(Request::ParamToken, item.bits, 0, 0, nullptr), Tag::Word, 0};
                    }
                    if (name == "m_scope") return {item.bits, Tag::Scope, 0};
                }
                if (owner == parameter_type_) {
                    if (name == "MemberImpl") {
                        reject(active_accessor != 0);
                        return {active_accessor, Tag::Method, 0};
                    }
                    if (name == "NameImpl") {
                        const auto has = read(Request::ParamName, item.bits, 0, 0, nullptr);
                        return has ? Cell{item.bits, Tag::Name, 0} : Cell{0, Tag::Null, 0};
                    }
                    if (name == "ClassImpl") {
                        return {read(Request::ParamType, item.bits, 0, 0, nullptr), Tag::Type, 0};
                    }
                    if (name == "PositionImpl") {
                        return {read(Request::ParamPosition, item.bits, 0, 0, nullptr), Tag::Word, 0};
                    }
                    if (name == "AttrsImpl") {
                        return {read(Request::ParamFlags, item.bits, 0, 0, nullptr), Tag::Word, 0};
                    }
                }
            }
            reject(false);
            return {};
        };

        const auto store_field = [&](uint32_t token, Cell self, Cell value) {
            uint32_t owner = 0;
            std::string_view name;
            field_info(token, owner, name, false);
            if (owner == span_type_ && self.tag == Tag::Address) {
                auto& span = reference(self);
                if (name == "_reference" && value.tag == Tag::Element && !value.length) {
                    span = {value.bits, Tag::Span, span.length};
                    return;
                }
                if (name == "_length" && value.tag == Tag::Word) {
                    reject(span.tag == Tag::Span);
                    span.length = static_cast<uint32_t>(value.bits);
                    return;
                }
                reject(false);
            }
            if (self.tag == Tag::Property && owner == runtime_property_ && name == "m_parameters") {
                reject(value.tag == Tag::Array && value.bits);
                read(Request::StorePropertyCache, self.bits, value.bits, 0, nullptr);
                return;
            }
            if (self.tag == Tag::Method && owner == runtime_method_ && name == "m_parameters") {
                reject(value.tag == Tag::Array && value.bits);
                read(Request::StoreMethodCache, self.bits, value.bits, 0, nullptr);
                return;
            }
            if (self.tag == Tag::Draft && self.bits && self.bits <= drafts.size()) {
                auto& draft = drafts[static_cast<size_t>(self.bits) - 1];
                if (owner == parameter_type_) {
                    if (name == "MemberImpl" && value.tag == Tag::Property) {
                        draft.member = value.bits;
                        draft.member_set = true;
                        return;
                    }
                    if (name == "NameImpl" && (value.tag == Tag::Name || value.tag == Tag::Null)) {
                        draft.name_param = value.tag == Tag::Name ? static_cast<uint32_t>(value.bits) : 0u;
                        draft.name_set = true;
                        return;
                    }
                    if (name == "ClassImpl" && value.tag == Tag::Type && value.bits) {
                        draft.type = static_cast<uint32_t>(value.bits);
                        draft.type_set = true;
                        return;
                    }
                    if (name == "PositionImpl" && value.tag == Tag::Word) {
                        draft.position = static_cast<uint32_t>(value.bits);
                        draft.position_set = true;
                        return;
                    }
                    if (name == "AttrsImpl" && value.tag == Tag::Word) {
                        draft.flags = static_cast<uint32_t>(value.bits);
                        draft.flags_set = true;
                        return;
                    }
                }
                if (owner == runtime_parameter_) {
                    if (name == "m_originalMember" && (value.tag == Tag::Method || value.tag == Tag::Null)) {
                        draft.original_member = value.bits;
                        return;
                    }
                    if (name == "m_nameIsCached" && value.tag == Tag::Word && value.bits <= 1) {
                        draft.name_cached = value.bits != 0;
                        return;
                    }
                    if (name == "m_tkParamDef" && value.tag == Tag::Word) {
                        draft.token = static_cast<uint32_t>(value.bits);
                        draft.token_set = true;
                        return;
                    }
                    if (name == "m_scope" && value.tag == Tag::Scope && value.bits) {
                        draft.scope_param = static_cast<uint32_t>(value.bits);
                        draft.scope_set = true;
                        return;
                    }
                    if (name == "m_signature" && value.tag == Tag::Signature && value.bits == 1) {
                        draft.signature = 1;
                        return;
                    }
                }
            }
            reject(false);
        };

        const auto run = [&](const auto& recurse, const Body& body, size_t level) -> Cell {
            reject(level <= depth_ + 1);
            const auto& fn = *body.method;
            const auto base = level * width;
            auto* args = registers.data() + base;
            auto* locals = args + 8;

            if (body.service == Service::MethodParameters) {
                reject(args[0].tag == Tag::Method && args[1].tag == Tag::Method && args[0].bits == args[1].bits &&
                       args[2].tag == Tag::Signature && args[2].bits == 2 &&
                       args[3].tag == Tag::Address && args[4].tag == Tag::Word && !args[4].bits &&
                       args[0].bits == active_accessor);
                reference(args[3]) = {0, Tag::Null, 0};
                const auto array_id = read(Request::MethodParameters, receiver.numeric().bits,
                                           active_accessor, active_is_setter ? 1u : 0u, nullptr);
                return {array_id, Tag::Array, 0};
            }
            if (body.service == Service::ArrayDataRef) {
                reject(args[0].tag == Tag::Array && args[0].bits);
                return {args[0].bits, Tag::Element, 0};
            }
            if (body.service == Service::IsReference) {
                return {1, Tag::Word, 0};
            }
            if (body.service == Service::UnsafeAs) {
                reject(args[0].tag == Tag::Element);
                return args[0];
            }
            if (body.service == Service::UnsafeAdd) {
                reject(args[0].tag == Tag::Element && args[1].tag == Tag::Word);
                const auto len = read(Request::ArrayLength, args[0].bits, 0, 0, nullptr);
                reject(args[0].length + args[1].bits < len);
                return {args[0].bits, Tag::Element, static_cast<uint32_t>(args[0].length + args[1].bits)};
            }
            if (body.service == Service::BulkMove) {
                reject(args[0].tag == Tag::Element && args[1].tag == Tag::Element &&
                       !args[0].length && !args[1].length && args[0].bits != args[1].bits &&
                       args[2].tag == Tag::Word && (args[2].bits % sizeof(uintptr_t)) == 0);
                const auto count = args[2].bits / sizeof(uintptr_t);
                read(Request::CopyArray, args[0].bits, args[1].bits, count, nullptr);
                return {};
            }
            if (body.service == Service::PollGC) return {};

            std::array<Cell, 16> stack{};
            size_t height = 0;
            const auto push = [&](Cell value) {
                reject(height < fn.max_stack && height < stack.size());
                stack[height++] = value;
            };
            const auto pop = [&]() {
                reject(height != 0);
                return stack[--height];
            };

            for (size_t pc = 0; pc < body.code.size();) {
                const auto& ins = body.code[pc++];
                tick(fn, ins);
                reject(!ins.constraint);
                const auto op = ins.op;
                const auto id = ins.operand;
                if (op >= 0x15 && op <= 0x20) {
                    push({id, Tag::Word, 0});
                    continue;
                }
                switch (op) {
                case 0x00: break;
                case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(args[id]); break;
                case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(locals[id]); break;
                case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: locals[id] = pop(); break;
                case 0x0f: push(address(base + id)); break;
                case 0x12: push(address(base + 8 + id)); break;
                case 0x14: push({0, Tag::Null, 0}); break;
                case 0x25: { const auto v = pop(); push(v); push(v); break; }
                case 0x26: pop(); break;
                case 0x2a: {
                    const auto result = returns(fn) ? pop() : Cell{};
                    reject(height == 0 && result.tag != Tag::Address);
                    return result;
                }
                case 0x2b: case 0x38: pc = ins.target; break;
                case 0x2c: case 0x39: if (!pop().bits) pc = ins.target; break;
                case 0x2d: case 0x3a: if (pop().bits) pc = ins.target; break;
                case 0x2e: case 0x33: {
                    const auto right = pop(), left = pop();
                    const bool equal = left.bits == right.bits && (!left.bits || left.tag == right.tag);
                    if (op == 0x2e ? equal : !equal) pc = ins.target;
                    break;
                }
                case 0x32: case 0x35: case 0x37: {
                    const auto right = pop(), left = pop();
                    reject(left.tag == Tag::Word && right.tag == Tag::Word);
                    const bool taken = op == 0x32
                        ? static_cast<int32_t>(left.bits) < static_cast<int32_t>(right.bits)
                        : op == 0x35 ? left.bits > right.bits : left.bits < right.bits;
                    if (taken) pc = ins.target;
                    break;
                }
                case 0x50: {
                    const auto ref = pop();
                    reject(ref.tag == Tag::Element && ref.bits);
                    const auto item = read(Request::ArrayGet, ref.bits, ref.length, 0, nullptr);
                    push(item ? Cell{item, Tag::Parameter, 0} : Cell{0, Tag::Null, 0});
                    break;
                }
                case 0x58: case 0x59: case 0x5a: case 0x5f: {
                    const auto right = pop(), left = pop();
                    reject(left.tag == Tag::Word && right.tag == Tag::Word);
                    uint64_t out = 0;
                    if (op == 0x58) out = static_cast<uint32_t>(left.bits + right.bits);
                    else if (op == 0x59) out = static_cast<uint32_t>(left.bits - right.bits);
                    else if (op == 0x5a) out = left.bits * right.bits;
                    else out = left.bits & right.bits;
                    push({out, Tag::Word, 0});
                    break;
                }
                case 0x69: {
                    const auto v = pop();
                    reject(v.tag == Tag::Word);
                    push({v.bits & UINT32_MAX, Tag::Word, 0});
                    break;
                }
                case 0xd3: case 0xe0: {
                    reject(height && stack[height - 1].tag == Tag::Word);
                    break;
                }
                case 0x74: {
                    const auto v = pop();
                    reject(id == runtime_parameter_ && (v.tag == Tag::Parameter || v.tag == Tag::Null));
                    push(v);
                    break;
                }
                case 0x75: {
                    const auto v = pop();
                    if (id == method_base_) {
                        push(v.tag == Tag::Method ? v : Cell{0, Tag::Null, 0});
                    } else if (id == runtime_type_) {
                        push(v.tag == Tag::Type ? v : Cell{0, Tag::Null, 0});
                    } else {
                        reject(false);
                    }
                    break;
                }
                case 0x7b: push(load_field(id, pop())); break;
                case 0x7d: {
                    const auto value = pop();
                    store_field(id, pop(), value);
                    break;
                }
                case 0x7e: {
                    reject(fn.token == empty_indices_->entry().method->token && id == empty_load_field_);
                    auto empty_id = read(Request::EmptyArray, 0, 0, 0, nullptr);
                    if (!empty_id) {
                        const auto& init = bodies_.at(empty_init_token_);
                        const auto next = base + width;
                        std::fill_n(registers.begin() + next, width, Cell{});
                        event(fn, ins, *init.method, "enter");
                        try {
                            recurse(recurse, init, level + 1);
                        } catch (...) {
                            event(fn, ins, *init.method, "unwind");
                            throw;
                        }
                        event(fn, ins, *init.method, "return");
                        empty_id = read(Request::EmptyArray, 0, 0, 0, nullptr);
                        reject(empty_id != 0);
                    }
                    push({empty_id, Tag::Array, 0});
                    break;
                }
                case 0x80: {
                    const auto value = pop();
                    reject(fn.token == empty_init_token_ && id == empty_store_field_ &&
                           value.tag == Tag::Array && value.bits &&
                           !read(Request::ArrayLength, value.bits, 0, 0, nullptr));
                    read(Request::StoreEmptyArray, value.bits, 0, 0, nullptr);
                    break;
                }
                case 0x8d: {
                    const auto count = pop();
                    reject(count.tag == Tag::Word && count.bits <= 64);
                    const bool valid_type = id == parameter_type_ ||
                        (id >> 24 == 27 && Shape(core_, t.blob(t.get(27, row(id), 0))).end({0x13, 0}));
                    reject(valid_type);
                    const auto array_id = read(Request::NewArray, count.bits, 0, 0, nullptr);
                    push({array_id, Tag::Array, 0});
                    break;
                }
                case 0x8e: {
                    const auto arr = pop();
                    reject(arr.tag == Tag::Array && arr.bits);
                    push({read(Request::ArrayLength, arr.bits, 0, 0, nullptr), Tag::Word, 0});
                    break;
                }
                case 0xa2: {
                    const auto value = pop(), index = pop(), arr = pop();
                    reject(arr.tag == Tag::Array && arr.bits && index.tag == Tag::Word &&
                           (value.tag == Tag::Parameter || value.tag == Tag::Null));
                    read(Request::ArraySet, arr.bits, index.bits, value.bits, nullptr);
                    break;
                }
                case 0xfe01: {
                    const auto right = pop(), left = pop();
                    const bool equal = left.bits == right.bits && (!left.bits || left.tag == right.tag);
                    push({equal ? 1u : 0u, Tag::Word, 0});
                    break;
                }
                case 0xfe15: {
                    reject(id >> 24 == 27 && span_type_spec(id));
                    auto& slot = reference(pop());
                    slot = {0, Tag::Span, 0};
                    break;
                }
                case 0xfe1c: {
                    reject(fn.type == "System.Buffer" && fn.name == "Memmove" && id >> 24 == 27 &&
                           Shape(core_, t.blob(t.get(27, row(id), 0))).end({0x1e, 0}));
                    push({sizeof(uintptr_t), Tag::Word, 0});
                    break;
                }
                case 0x28: case 0x6f: case 0x73: {
                    const auto found = bodies_.find(id);
                    if (found == bodies_.end()) throw StorageError{5, "unprojected index parameter dependency"};
                    const auto& child = found->second;
                    const auto& target = *child.method;
                    const bool construct = op == 0x73;
                    const bool instance = !(target.flags & 0x10u);
                    const bool base_ctor = op == 0x28 && fn.name == ".ctor" && target.name == ".ctor";
                    reject(level <= depth_ && (construct || base_ctor) == (target.name == ".ctor") &&
                           (op != 0x6f || instance) && target.parameter_count < 8);
                    const auto next = base + width;
                    std::fill_n(registers.begin() + next, width, Cell{});
                    for (size_t i = target.parameter_count; i; --i) {
                        registers[next + i - 1 + instance] = pop();
                    }
                    bool span_ctor = false;
                    bool param_ctor = false;
                    size_t draft_index = 0;
                    if (construct) {
                        if (target.type == "System.ReadOnlySpan`1") {
                            span_ctor = true;
                            registers[next + 15] = {0, Tag::Span, 0};
                            registers[next] = address(next + 15);
                        } else if (target.type == "System.Reflection.RuntimeParameterInfo") {
                            param_ctor = true;
                            reject(drafts.size() < 64 && registers[next + 1].tag == Tag::Parameter &&
                                   registers[next + 2].tag == Tag::Property);
                            drafts.push_back({});
                            draft_index = drafts.size();
                            registers[next] = {draft_index, Tag::Draft, 0};
                        } else {
                            reject(false);
                        }
                    } else if (instance) {
                        registers[next] = pop();
                        if (op == 0x6f) reject(registers[next].bits != 0);
                    }
                    const bool service = child.service != Service::Body;
                    event(fn, ins, target, service ? "service" : "enter");
                    Cell result;
                    try {
                        result = recurse(recurse, child, level + 1);
                    } catch (...) {
                        if (!service) event(fn, ins, target, "unwind");
                        throw;
                    }
                    if (!service) event(fn, ins, target, "return");
                    if (span_ctor) {
                        push(registers[next + 15]);
                    } else if (param_ctor) {
                        const auto& d = drafts[draft_index - 1];
                        reject(d.member_set && d.member == receiver.numeric().bits && d.name_set &&
                               d.name_cached && d.type_set && d.position_set && d.flags_set &&
                               d.token_set && d.scope_set && d.signature == 1 &&
                               (!d.name_param || d.name_param == d.scope_param));
                        const Draft committed{d.member, d.scope_param, d.type, d.position, d.flags, d.token,
                                              d.name_param != 0};
                        const auto created = read(Request::CommitParameter, 0, 0, 0, &committed);
                        push({created, Tag::Parameter, 0});
                    } else if (returns(target)) {
                        push(result);
                    }
                    break;
                }
                default:
                    throw StorageError{5, "unprojected index parameter opcode"};
                }
            }
            throw StorageError{3, "index parameter body falls through"};
        };

        registers[0] = {receiver.numeric().bits, Tag::Property, 0};
        const auto output = run(run, bodies_.at(key_), 0);
        reject(output.tag == Tag::Array && output.bits != 0);
        return Value::from({Kind::MemberArray, output.bits});
    }

private:
    enum class Service {
        Body, MethodParameters, ArrayDataRef, IsReference, UnsafeAs, UnsafeAdd, BulkMove, PollGC
    };
    struct Body {
        const Method* method;
        Service service;
        std::vector<Instruction> code;
    };

    const Module& core_;
    uint32_t key_ = 0;
    uint32_t parameter_type_ = 0;
    uint32_t runtime_parameter_ = 0;
    uint32_t runtime_property_ = 0;
    uint32_t method_base_ = 0;
    uint32_t runtime_method_ = 0;
    uint32_t runtime_type_ = 0;
    uint32_t span_type_ = 0;
    uint32_t array_type_ = 0;
    uint32_t empty_load_field_ = 0;
    uint32_t empty_store_field_ = 0;
    uint32_t empty_init_token_ = 0;
    std::unique_ptr<LinkedArrayEmpty> empty_indices_;
    std::map<uint32_t, Body> bodies_;
    std::map<uint32_t, uint32_t> fields_;
    size_t bytes_ = 0;
    size_t depth_ = 0;

    static void require(bool ok, const char* reason = "unsupported index parameter graph") {
        if (!ok) throw metadata::ParseError{5, 0, reason};
    }
    static uint32_t row(uint32_t token) { return token & 0xffffffu; }

    bool named(uint32_t token, std::string_view ns, std::string_view name) const {
        const auto& t = core_.tables;
        return token >> 24 == 2 && row(token) && row(token) <= t.count(2) &&
               t.string(t.get(2, row(token), 1)) == name && t.string(t.get(2, row(token), 2)) == ns;
    }

    uint32_t parent(uint32_t token) const {
        const auto coded = core_.tables.get(2, row(token), 3);
        if (!coded) return 0;
        require((coded & 3u) == 0 && (coded >> 2) <= core_.tables.count(2));
        return 0x02000000u | (coded >> 2);
    }

    uint32_t find_type(std::string_view ns, std::string_view name) const {
        const auto& t = core_.tables;
        uint32_t found = 0;
        for (uint32_t r = 1; r <= t.count(2); ++r) {
            const auto id = 0x02000000u | r;
            if (!named(id, ns, name)) continue;
            require(!found);
            found = id;
        }
        require(found != 0);
        return found;
    }

    uint32_t find_method(std::string_view type, std::string_view name, std::initializer_list<uint8_t> sig) const {
        uint32_t found = 0;
        for (const auto& m : core_.image.methods) {
            if (m.type != type || m.name != name) continue;
            if (!Shape(core_, {m.signature_offset, m.signature_size}).end(sig)) continue;
            require(!found);
            found = m.token;
        }
        require(found != 0);
        return found;
    }

    const Method& override_method(const Method& slot, std::string_view type) const {
        require((slot.flags & 0x50u) == 0x40u);
        const auto* bytes = core_.image.bytes.data();
        const auto declaration = core_.owners.at(slot.token);
        const Method* found = nullptr;
        for (const auto& m : core_.image.methods) {
            if (m.type != type || m.name != slot.name || (m.flags & 0x157u) != ((slot.flags & 7u) | 0x40u) ||
                m.signature_size != slot.signature_size ||
                !std::equal(bytes + slot.signature_offset, bytes + slot.signature_offset + slot.signature_size,
                            bytes + m.signature_offset)) continue;
            auto current = core_.owners.at(m.token);
            for (unsigned i = 0; current && current != declaration && i < 4; ++i) current = parent(current);
            require(!found && current == declaration);
            found = &m;
        }
        require(found != nullptr, "missing runtime index parameter override");
        return *found;
    }

    bool returns(const Method& method) const {
        const auto idx = (method.calling_convention & 0x10u) ? 3u : 2u;
        require(idx < method.signature_size);
        return core_.image.bytes.at(method.signature_offset + idx) != 1;
    }

    bool span_type_spec(uint32_t token) const {
        const auto spec = metadata::read_type_spec(core_.pe, core_.tables, token, {1, 0});
        using E = metadata::ElementType;
        const auto& parts = spec.type.children;
        return spec.type.kind == E::GenericInst && parts.size() == 2 &&
               parts[0].kind == E::ValueType && parts[0].type_token == span_type_ &&
               ((parts[1].kind == E::Class && parts[1].type_token == parameter_type_) ||
                (parts[1].kind == E::Var && !parts[1].variable));
    }

    uint32_t span_member(uint32_t ref, bool field) const {
        const auto& t = core_.tables;
        const auto coded = t.get(10, row(ref), 0);
        if ((coded & 7u) != 4u) return 0;
        if (!span_type_spec(0x1b000000u | (coded >> 3))) return 0;
        const auto name = t.string(t.get(10, row(ref), 1));
        const auto sig = t.blob(t.get(10, row(ref), 2));
        const auto table = field ? 4u : 6u;
        const auto col = field ? 4u : 5u;
        const auto owner_rid = row(span_type_);
        const auto begin = t.get(2, owner_rid, col);
        const auto end = owner_rid == t.count(2) ? t.count(table) + 1 : t.get(2, owner_rid + 1, col);
        const auto* bytes = core_.image.bytes.data();
        uint32_t found = 0;
        for (uint32_t i = begin; i < end; ++i) {
            if (t.string(t.get(table, i, field ? 1 : 3)) != name) continue;
            const auto candidate = t.blob(t.get(table, i, field ? 2 : 4));
            if (candidate.size == sig.size &&
                std::equal(bytes + candidate.offset, bytes + candidate.offset + candidate.size, bytes + sig.offset)) {
                require(!found);
                found = (table << 24) | i;
            }
        }
        return found;
    }

    uint32_t resolve_spec(uint32_t key) const {
        const auto spec = metadata::read_method_spec(core_.pe, core_.tables, key, {1, 1});
        if (spec.method_token >> 24 != 6 || spec.arguments.empty() || spec.arguments.size() > 2) return 0;
        const auto& fn = core_.image.methods.at(row(spec.method_token) - 1);
        using E = metadata::ElementType;
        const auto& arg0 = spec.arguments[0];
        if (spec.arguments.size() == 1) {
            if (fn.token == empty_indices_->entry().method->token) {
                require((arg0.kind == E::Class && arg0.type_token == parameter_type_) ||
                        (arg0.kind == E::Var && !arg0.variable));
                return spec.method_token;
            }
            if ((fn.type == "System.Runtime.InteropServices.MemoryMarshal" && fn.name == "GetArrayDataReference") ||
                (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "Add") ||
                (fn.type == "System.Buffer" && fn.name == "Memmove")) {
                return (arg0.kind == E::Var && !arg0.variable) ? spec.method_token : 0u;
            }
            if (fn.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                fn.name == "IsReferenceOrContainsReferences") {
                return (arg0.kind == E::MethodVar && !arg0.variable) ? spec.method_token : 0u;
            }
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "As") {
            return (arg0.kind == E::MethodVar && !arg0.variable && spec.arguments[1].kind == E::U1)
                ? spec.method_token : 0u;
        }
        return 0;
    }

    bool service_edge(uint32_t key, const Method& fn) {
        Shape sig(core_, {fn.signature_offset, fn.signature_size});
        Service svc;
        if (fn.type == "System.Reflection.RuntimeParameterInfo" && fn.name == "GetParameters" &&
            fn.parameter_count == 5 && (fn.flags & 0x10u)) {
            svc = Service::MethodParameters;
        } else if (fn.type == "System.Runtime.InteropServices.MemoryMarshal" &&
                   fn.name == "GetArrayDataReference" && (fn.flags & 0x10u) &&
                   sig.end({0x10, 1, 1, 0x10, 0x1e, 0, 0x1d, 0x1e, 0})) {
            svc = Service::ArrayDataRef;
        } else if (fn.type == "System.Runtime.CompilerServices.RuntimeHelpers" &&
                   fn.name == "IsReferenceOrContainsReferences" && (fn.flags & 0x10u) &&
                   sig.end({0x10, 1, 0, 2})) {
            svc = Service::IsReference;
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "As" &&
                   (fn.flags & 0x10u) && fn.impl_flags == 0x100u &&
                   sig.end({0x10, 2, 1, 0x10, 0x1e, 1, 0x10, 0x1e, 0})) {
            svc = Service::UnsafeAs;
        } else if (fn.type == "System.Runtime.CompilerServices.Unsafe" && fn.name == "Add" &&
                   (fn.flags & 0x10u) && fn.impl_flags == 0x100u &&
                   sig.end({0x10, 1, 2, 0x10, 0x1e, 0, 0x10, 0x1e, 0, 0x18})) {
            svc = Service::UnsafeAdd;
        } else if (fn.type == "System.Buffer" && fn.name == "BulkMoveWithWriteBarrierInternal" &&
                   (fn.flags & 0x10u) && !fn.il_size && fn.impl_flags == 0x1000u &&
                   sig.end({0, 3, 1, 0x10, 5, 0x10, 5, 0x19})) {
            svc = Service::BulkMove;
        } else if (fn.type == "System.Threading.Thread" && fn.name == "FastPollGC" &&
                   (fn.flags & 0x10u) && sig.end({0, 0, 1})) {
            svc = Service::PollGC;
        } else {
            return false;
        }
        bodies_.emplace(key, Body{&fn, svc, {}});
        return true;
    }

    bool approved(const Method& m) const {
        const auto& type = m.type;
        const auto& name = m.name;
        if (type == "System.Reflection.RuntimePropertyInfo") {
            return name == "GetIndexParameters" || name == "GetIndexParametersSpan" ||
                   name == "GetGetMethod" || name == "GetSetMethod" || name == "get_Signature";
        }
        if (type == "System.Reflection.Associates") return name == "IncludeAccessor";
        if (type == "System.Reflection.MethodInfo") return name == "op_Inequality" || name == "op_Equality";
        if (type == "System.Reflection.RuntimeMethodInfo") {
            return name == "GetParametersAsSpan" || name == "FetchNonReturnParameters" || name == "get_Signature";
        }
        if (type == "System.Reflection.RuntimeParameterInfo") {
            return (name == "GetParameters" && m.parameter_count == 3) ||
                   (name == ".ctor" && m.parameter_count == 2) ||
                   name == "get_Name" || name == "get_ParameterType" || name == "get_MetadataToken";
        }
        if (type == "System.Reflection.ParameterInfo") {
            return name == ".ctor" || name == "get_Position" || name == "get_Attributes";
        }
        if (type == "System.Object") return name == ".ctor" && !m.parameter_count;
        if (type == "System.Type") return name == "op_Equality" && m.parameter_count == 2;
        if (type == "System.Reflection.MetadataToken") return name == "IsNullToken";
        if (type == "System.ReadOnlySpan`1") {
            return (name == ".ctor" && m.parameter_count == 1) ||
                   (name == "op_Implicit" && m.parameter_count == 1) ||
                   name == "get_Length" || name == "get_Item" || name == "ToArray";
        }
        if (type == "System.Array") return m.token == empty_indices_->entry().method->token;
        if (type == "System.Buffer") {
            return (name == "Memmove" && (m.calling_convention & 0x10u)) || name == "BulkMoveWithWriteBarrier";
        }
        return false;
    }

    void bind_body(uint32_t key, const Method& fn, size_t level) {
        require(fn.il_size && fn.il_size <= 512 && !fn.has_sections && fn.max_stack <= 16 &&
                fn.local_count <= 8 && fn.parameter_count < 8 && bytes_ + fn.il_size <= 4096,
                "unsupported index parameter method shape");
        Function body;
        body.method = &fn;
        decode(core_, body);
        bytes_ += fn.il_size;
        const auto saved = bodies_.emplace(key, Body{&fn, Service::Body, std::move(body.code)});
        for (const auto& op : saved.first->second.code) {
            require(!op.tail && !op.read_only && !op.alignment);
            if (op.constraint) {
                require(fn.type == "System.Reflection.RuntimeParameterInfo" &&
                        fn.name == "get_Name" && op.op == 0x6f);
            }
            if (op.is_volatile) {
                require(fn.type == "System.Reflection.RuntimeParameterInfo" &&
                        (fn.name == ".ctor" || fn.name == "get_Name") &&
                        (op.op == 0x7b || op.op == 0x7d));
            }
            if (op.op == 0x28 || op.op == 0x6f || op.op == 0x73) bind(op.operand, level + 1);
            if ((op.op == 0x7b || op.op == 0x7d) && op.operand >> 24 == 10) {
                const auto resolved = span_member(op.operand, true);
                require(resolved != 0);
                fields_.emplace(op.operand, resolved);
            }
        }
    }

    void bind(uint32_t key, size_t level) {
        require(level <= 16 && bodies_.size() < 64);
        depth_ = std::max(depth_, level);
        if (bodies_.count(key)) return;
        uint32_t token = key;
        if (key >> 24 == 43) token = resolve_spec(key);
        else if (key >> 24 == 10) token = span_member(key, false);
        if (token >> 24 != 6) return;
        const auto& declaration = core_.image.methods.at(row(token) - 1);
        require(declaration.token == token);
        const Method* target = &declaration;
        if (declaration.type == "System.Reflection.MethodBase" && declaration.name == "GetParametersAsSpan") {
            target = &override_method(declaration, "System.Reflection.RuntimeMethodInfo");
        } else if (declaration.type == "System.Reflection.ParameterInfo" &&
                   (declaration.name == "get_Name" || declaration.name == "get_ParameterType" ||
                    declaration.name == "get_MetadataToken")) {
            target = &override_method(declaration, "System.Reflection.RuntimeParameterInfo");
        }
        if (service_edge(key, *target)) return;
        if (!approved(*target)) return;
        bind_body(key, *target, level);
    }
};

}  // namespace novaclr::vm::typed

#endif
