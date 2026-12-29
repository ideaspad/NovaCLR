#ifndef NOVACLR_VM_TYPED_PARAMETER_DEFAULT_EXECUTE_H
#define NOVACLR_VM_TYPED_PARAMETER_DEFAULT_EXECUTE_H

#include "vm/typed/parameter_default.h"
#include "vm/typed/storage.h"

#include <exception>

namespace novaclr::vm::typed {

template<class Value, class Tick, class Event, class Read>
Value ParameterDefaultInvocation::execute(Value receiver, const std::vector<Value>&, Tick tick,
                                           Event event, Read provider) const {
    const auto& read = provider.read;
    auto& statics = provider.statics;
    // Addresses name execution-local cells. The local TypeDef and CoreLib's
    // TypeDefs have separate identity ranges, even for coincident row ids.
    enum class Tag {
        Number, Object, Text, Null, Parameter, Address, Scope, Import, Buffer, Type, Handle, Table,
        Literal, Span, RuntimeCache, BoxCache, Allocator, AllocatorArgument, Allocation, Data,
        Attribute, Attributes, Record, Records, Constructor, Arguments, Argument, ArgumentBox,
        Iterator, Auxiliary, Decimal, Date, DecimalBox, ArgumentException
    };
    struct Cell {
        uint64_t bits;
        Tag tag;
        uint32_t length = 0;
        uint64_t upper = 0;
        bool wide = false;
        Cell(uint64_t data = 0, Tag category = Tag::Number) : bits(data), tag(category) {}
    };
    const auto reject = [](bool valid) {
        if (!valid) throw StorageError{5, "unsupported parameter default instruction"};
    };
    const auto query = [&](Request request) { return read(request, Kind::Void, 0); };
    const auto attribute = query(Request::AttributeTag);
    const bool no_constant = !query(Request::Tag) && !attribute;
    reject(!attribute || (attribute >= 8 && attribute <= 10));
    const auto ctor_key = attribute ? attribute_ctors_.at(static_cast<size_t>(attribute - 8)) : 0;
    const auto attribute_type = ctor_key ? core_.owners.at(ctor_key) : 0;
    const auto argument_count = ctor_key ? image().methods.at(row(ctor_key) - 1).parameter_count : 0;
    reject(!attribute || (attribute_type && bodies_.count(ctor_key)));
    const auto& tables = core_.tables;
    const auto declared_id = query(Request::DeclaredKind);
    const auto kind = static_cast<Kind>(declared_id);
    const auto declaration = query(Request::EnumType);
    const auto byref = query(Request::ByRef);
    const bool reference_type = !declaration && !byref && (declared_id > 0xffffu ||
        array_identity(static_cast<uint32_t>(declared_id)) != nullptr);
    uint64_t runtime_type = 0;
    if (declaration) {
        reject(enum_base_ && (declaration >> 24) == 2);
        runtime_type = (uint64_t{1} << 32) | declaration;
    } else if (byref) {
        reject(no_constant);
        runtime_type = (uint64_t{2} << 32) | byref;
    } else if (reference_type) {
        reject(no_constant || query(Request::Tag) == 0x12u);
        runtime_type = (uint64_t{3} << 32) | declared_id;
    } else if (!query(Request::NoDefault) || missing_) {
        for (uint32_t rid = 1; rid <= tables.count(2); ++rid) {
            const auto id = 0x02000000u | rid;
            if (primitive(id) == kind) {
                reject(!runtime_type);
                runtime_type = id;
            }
        }
        reject(runtime_type != 0);
    }
    constexpr size_t width = 17;
    const auto cache = width * (depth_ + 1);
    std::vector<Cell> registers(cache + 3);
    // Runtime-owned, per-query handles for this closed integer enum. The
    // actual managed cache accessors still check and read both fields.
    if (declaration) {
        registers[cache] = {runtime_type, Tag::RuntimeCache};
        registers[cache + 1] = {runtime_type, Tag::BoxCache};
    }
    const auto storage_size = kind == Kind::I8 || kind == Kind::U8 ? 1u :
        kind == Kind::I16 || kind == Kind::U16 ? 2u : kind == Kind::I32 || kind == Kind::U32 ? 4u : 8u;
    bool allocated = false;
    uint64_t boxed = 0;
    const auto address = [](size_t slot) { return Cell{slot + 1, Tag::Address}; };
    const auto reference = [&](Cell value) -> Cell& {
        reject(value.tag == Tag::Address && value.bits && value.bits <= registers.size());
        return registers.at(static_cast<size_t>(value.bits) - 1);
    };
    const auto dereference = [&](Cell value) { return value.tag == Tag::Address ? reference(value) : value; };
#include "vm/typed/parameter_attribute_fields.inc"

    const auto load = [&](uint32_t token, Cell self, bool shared) -> Cell {
        if (token >> 24 == 10) token = fields_.at(token);
        const auto owner = core_.owners.at(token);
        const auto rid = row(token);
        reject((token >> 24) == 4 && ((tables.get(4, rid, 0) & 0x10u) != 0) == shared);
        const auto name = tables.string(tables.get(4, rid, 1));
        const auto item = dereference(self);
        if (shared) {
            if (named(owner, "System", "BitConverter") && name == "IsLittleEndian") {
                const uint16_t marker = 1;
                return {*reinterpret_cast<const unsigned char*>(&marker)};
            }
            if (named(owner, "System", "IntPtr") && name == "Zero") return {};
            if (named(owner, "System", "DBNull") && name == "Value") return {query(Request::DbNull), Tag::Object};
            if (named(owner, "System", "Type") && name == "Missing") return {query(Request::Missing), Tag::Object};
            if (named(owner, "System", "String") && name == "Empty") return {query(Request::Empty), Tag::Text};
        } else if (item.tag == Tag::Parameter) {
            if (named(owner, "System.Reflection", "RuntimeParameterInfo")) {
                if (name == "m_noMetadata") return {};
                if (name == "m_noDefaultValue") return {query(Request::NoDefault)};
                if (name == "m_tkParamDef") return {query(Request::Token)};
                if (name == "m_scope") return {1, Tag::Scope};
            }
            if (named(owner, "System.Reflection", "ParameterInfo")) {
                if (name == "AttrsImpl") return {query(Request::Flags)};
                if (name == "ClassImpl") return {runtime_type, Tag::Type};
            }
        } else if (item.tag == Tag::Scope && named(owner, "System.Reflection", "MetadataImport") &&
                   name == "m_metadataImport2") return {1, Tag::Import};
        else if (item.tag == Tag::Handle && named(owner, "System", "RuntimeTypeHandle") && name == "m_type")
            return {item.bits, Tag::Type};
        else if (item.tag == Tag::Type && named(owner, "System", "RuntimeType") && name == "m_handle")
            return {(item.bits << 2) | (byref && item.bits == runtime_type ? 2u : 0u), Tag::Table};
        else if (item.tag == Tag::Table && named(owner, "System.Runtime.CompilerServices", "TypeHandle") &&
                 name == "m_asTAddr") return item;
        else if (item.tag == Tag::Table && named(owner, "System.Runtime.CompilerServices", "MethodTable")) {
            const bool local = declaration && (item.bits >> 2) == runtime_type;
            const bool ref_object = reference_type && (item.bits >> 2) == runtime_type;
            if (name == "Flags" && (local || ref_object)) return {};
            if (name == "Flags" && missing_ && (item.bits >> 2) == runtime_type) {
                // ParameterSignature admits concrete primitives and the two
                // compiler value types here. None is a Nullable<T> TypeSpec.
                reject(kind == Kind::I32 || kind == Kind::Object || kind == Kind::String ||
                       kind == Kind::Decimal || kind == Kind::DateTime);
                return {};
            }
            if (name == "Flags" && attribute && (item.bits >> 2) == attribute_type) {
                // Only the interface category is queried on a constant attribute class.
                reject((tables.get(2, row(attribute_type), 0) & 0x20u) == 0);
                return {};
            }
            if (name == "AuxiliaryData" && attribute && (item.bits >> 2) == parent(attribute_type))
                return {item.bits >> 2, Tag::Auxiliary};
            if (name == "ParentMethodTable") {
                if (ref_object) return {uint64_t{0}, Tag::Table};
                reject(local || (item.bits >> 2) <= UINT32_MAX);
                return {uint64_t{local ? enum_base_ : parent(static_cast<uint32_t>(item.bits >> 2))} << 2, Tag::Table};
            }
        } else if (item.tag == Tag::Type && declaration && item.bits == runtime_type &&
                   named(owner, "System", "RuntimeType") && name == "m_cache") return address(cache);
        else if (item.tag == Tag::Span && named(owner, "System", "ReadOnlySpan`1")) {
            if (name == "_reference") return {item.bits, Tag::Address};
            if (name == "_length") return {item.length};
        } else if (item.tag == Tag::BoxCache && item.bits == runtime_type && nested_runtime(owner, "BoxCache")) {
            if (name == "_pfnAllocator") return {runtime_type, Tag::Allocator};
            if (name == "_allocatorFirstArg") return {runtime_type, Tag::AllocatorArgument};
            if (name == "_nullableValueOffset") return {};
            if (name == "_pMT") return {runtime_type << 2, Tag::Table};
            if (name == "_valueTypeSize") return {storage_size};
        }
        return attribute_load(owner, name, item);
    };
    const auto store = [&](uint32_t token, Cell self, Cell value) {
        if (token >> 24 == 10) token = fields_.at(token);
        const auto owner = core_.owners.at(token);
        const auto name = tables.string(tables.get(4, row(token), 1));
        if (missing_ && self.tag == Tag::Address && reference(self).tag == Tag::ArgumentException) {
            auto& error = reference(self);
            if (named(owner, "System", "Exception") && name == "_message" && value.tag == Tag::Text)
                error.bits = value.bits;
            else if (named(owner, "System", "Exception") && name == "_HResult" && value.tag == Tag::Number)
                error.upper = static_cast<uint32_t>(value.bits);
            else if (named(owner, "System", "Exception") && name == "_xcode" && value.tag == Tag::Number)
                return; // The VM uses managed fault records, without an OS exception code.
            else if (named(owner, "System", "ArgumentException") && name == "_paramName" && value.tag == Tag::Literal)
                error.length = static_cast<uint32_t>(read(Request::LiteralString, Kind::Void, value.bits));
            else reject(false);
            return;
        }
        if (self.tag == Tag::Parameter && named(owner, "System.Reflection", "RuntimeParameterInfo") &&
            name == "m_noDefaultValue" && no_constant && value.tag == Tag::Number && value.bits == 1) {
            query(Request::CacheNoDefault);
            return;
        }
        if (named(owner, "System", "ReadOnlySpan`1")) {
            auto& span = reference(self);
            if (name == "_reference" && value.tag == Tag::Address && reference(value).tag == Tag::Number)
                span = {value.bits, Tag::Span};
            else if (name == "_length" && span.tag == Tag::Span && value.tag == Tag::Number && value.bits <= 8)
                span.length = static_cast<uint32_t>(value.bits);
            else reject(false);
        } else if (named(owner, "System", "RuntimeTypeHandle") && name == "m_type" && value.tag == Tag::Type)
            reference(self) = {value.bits, Tag::Handle};
        else if (named(owner, "System.Runtime.CompilerServices", "TypeHandle") && name == "m_asTAddr" &&
                 value.tag == Tag::Table) reference(self) = value;
        else attribute_store(owner, name, self, value);
    };
    std::array<uint32_t, 3> initialized_types{};
    const auto run = [&](const auto& recurse, const Body& body, size_t level) -> Cell {
        reject(level <= depth_);
        const auto& fn = *body.method;
        const auto base = level * width;
        auto* args = registers.data() + base;
        auto* locals = args + 8;
        if (body.service == Service::Resource) {
            reject(missing_ && args[0].tag == Tag::Literal);
            return {read(Request::Resource, Kind::Void, args[0].bits), Tag::Text};
        }
        if (body.service == Service::AttributeData) {
            reject((no_constant || attribute) && args[0].tag == Tag::Parameter);
            return record_array(Tag::Records, attribute ? 1u : 0u);
        }
        if (body.service == Service::Attributes) {
            reject((no_constant || attribute) && args[0].tag == Tag::Parameter && args[1].tag == Tag::Type &&
                   !args[2].bits && args[1].bits <= UINT32_MAX);
            auto current = attribute_type;
            for (unsigned i = 0; current && current != args[1].bits && i < 4; ++i) current = parent(current);
            return record_array(Tag::Attributes, current && current == args[1].bits ? 1u : 0u);
        }
        if (body.service == Service::GenericVariable) {
            reject(args[0].tag == Tag::Type && ((attribute && args[0].bits == attribute_type) ||
                   ((byref || reference_type) && args[0].bits == runtime_type)));
            return {}; // Concrete attribute classes and byref descriptors have no generic variable slot.
        }
        if (body.service == Service::ArrayView) {
            reject(args[0].tag == Tag::Records || args[0].tag == Tag::Arguments);
            return args[0];
        }
        if (body.service == Service::ExposedAddress) {
            reject(args[0].bits == cache + 3 && reference(args[0]).tag == Tag::Type);
            return args[0];
        }
        if (body.service == Service::ContainsReferences) {
            reject(body.argument == 10);
            return {};
        }
        if (body.service == Service::Retype) {
            if (body.argument == 10) reject(reference(args[0]).tag == Tag::Number && args[0].bits <= base);
            else if (nested_runtime(body.argument, "RuntimeTypeCache")) reject(args[0].tag == Tag::RuntimeCache);
            else reject(args[0].tag == Tag::Allocation && allocated);
            return args[0];
        }
        if (body.service == Service::ReadByte) {
            const auto& source = reference(args[0]);
            reject(source.tag == Tag::Number);
            return {source.bits & 255u};
        }
        if (body.service == Service::Move) {
            const auto& source = reference(args[1]);
            reject(allocated && !boxed && args[0].tag == Tag::Data && args[0].bits == runtime_type &&
                   source.tag == Tag::Number && args[2].tag == Tag::Number && args[2].bits == storage_size);
            const auto budget = query(Request::Budget);
            auto remaining = budget;
            uint64_t destination = 0;
            const auto trace = [&](const Method& from, const Instruction& op, const Method& target, const char* stage) {
                if (stage) event(from, op, target, stage);
            };
            try {
                move_->run(reinterpret_cast<const unsigned char*>(&source.bits),
                           reinterpret_cast<unsigned char*>(&destination), storage_size, remaining, 3, trace);
            } catch (...) {
                read(Request::Charge, Kind::Void, budget - remaining);
                throw;
            }
            read(Request::Charge, Kind::Void, budget - remaining);
            boxed = read(Request::EnumBox, kind, destination);
            return {};
        }
        if (body.service == Service::Metadata) {
            reject(args[0].tag == Tag::Import && args[1].bits == query(Request::Token) &&
                   (args[1].bits & 0xffffffu) && !query(Request::NoDefault));
            const auto tag = query(Request::Tag);
            // A non-nil Param without a Constant row returns ELEMENT_TYPE_VOID.
            reference(args[2]) = {query(Request::Literal)};
            reference(args[3]) = {tag == 14 ? 1u : 0u, Tag::Buffer};
            reference(args[4]) = {query(Request::TextLength)};
            reference(args[5]) = {tag ? tag : 1u};
            return {};
        }
        if (body.service == Service::String) {
            reject(args[1].tag == Tag::Buffer && args[1].bits && !args[2].bits &&
                   args[3].bits == query(Request::TextLength));
            return {query(Request::Text), Tag::Text};
        }
        std::array<Cell, 16> stack{};
        size_t height = 0;
        auto push = [&](Cell value) {
            reject(height < fn.max_stack && height < stack.size());
            stack[height++] = value;
        };
        auto pop = [&]() {
            reject(height != 0);
            return stack[--height];
        };
        size_t resume = 0;
        std::exception_ptr pending;
        const auto& cleanup = body.cleanup;
        for (size_t pc = 0; pc < body.code.size();) {
            const auto& ins = body.code[pc++];
            tick(fn, ins);
            const auto index = ins.operand;
            const auto op = ins.op;
            reject(!ins.constraint || (body.argument == 8 && op == 0x6f));
            if (op >= 0x15 && op <= 0x20) {
                push({index});
                continue;
            }
            try {
            switch (op) {
            case 0x00: break;
            case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: push(args[index]); break;
            case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: push(locals[index]); break;
            case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: locals[index] = pop(); break;
            case 0x0f: push(address(base + index)); break;
            case 0x12: push(address(base + 8 + index)); break;
            case 0x14: push({0, Tag::Null}); break;
            case 0x21: push({ins.wide}); break;
            case 0xde: case 0xdd:
                reject(pc > cleanup.begin && pc <= cleanup.end && ins.target >= cleanup.handler_end && !resume);
                height = 0;
                resume = ins.target;
                pc = cleanup.handler;
                break;
            case 0xdc:
                reject(pc == cleanup.handler_end && !height);
                if (pending) std::rethrow_exception(pending);
                reject(resume != 0);
                pc = resume;
                resume = 0;
                break;
            case 0x25: { const auto value = pop(); push(value); push(value); break; }
            case 0x26: pop(); break;
            case 0x29: {
                // Only the validated allocator field can supply this calli.
                // Publish the storage after the managed copy has completed.
                const auto pointer = pop(), first = pop();
                reject(declaration && !allocated && pointer.tag == Tag::Allocator &&
                       first.tag == Tag::AllocatorArgument && first.bits == runtime_type && pointer.bits == runtime_type);
                allocated = true;
                push({runtime_type, Tag::Allocation});
                break;
            }
            case 0x2a: {
                const auto output = height ? pop() : Cell{};
                if (output.tag == Tag::Address) {
                    const auto* sig = image().bytes.data() + fn.signature_offset;
                    reject(output.bits && (output.bits <= base || output.bits == cache + 2) &&
                           sig[(sig[0] & 16u) ? 3 : 2] == 0x10);
                }
                reject(!height);
                if (output.tag == Tag::Allocation) {
                    reject(boxed && output.bits == runtime_type);
                    return {boxed, Tag::Object};
                }
                return output;
            }
            case 0x2b: case 0x38: pc = ins.target; break;
            case 0x2c: case 0x39: if (!pop().bits) pc = ins.target; break;
            case 0x2d: case 0x3a: if (pop().bits) pc = ins.target; break;
            case 0x2e: case 0x33: case 0x2f: {
                const auto right = pop(), left = pop();
                const bool equal = left.bits == right.bits && (!left.bits || left.tag == right.tag);
                if (op == 0x2f ? ((left.bits ^ 0x80000000u) >= (right.bits ^ 0x80000000u)) :
                    (op == 0x2e ? equal : !equal)) pc = ins.target;
                break;
            }
            case 0x31: case 0x34: case 0x35: case 0x36: case 0x37: {
                const auto right = pop(), left = pop();
                reject(right.tag == Tag::Number && left.tag == Tag::Number);
                const auto x = left.bits, y = right.bits;
                if (op == 0x31 ? (x ^ 0x80000000u) <= (y ^ 0x80000000u) :
                    op == 0x34 ? x >= y : op == 0x35 ? x > y : op == 0x36 ? x <= y : x < y)
                    pc = ins.target;
                break;
            }
            case 0x45: {
                const auto n = static_cast<uint32_t>(pop().bits);
                if (n < ins.targets.size()) pc = ins.targets[n];
                break;
            }
            case 0x46: case 0x47: case 0x48: case 0x49: case 0x4a: case 0x4b: case 0x4c:
            case 0x4e: case 0x4f: case 0x50: {
                auto value = reference(pop());
                if (op != 0x50) {
                    reject(value.tag == Tag::Number);
                    if (op == 0x46 || op == 0x47) value.bits &= 0xffu;
                    if (op == 0x48 || op == 0x49) value.bits &= 0xffffu;
                    if (op == 0x4a || op == 0x4b || op == 0x4e) value.bits &= UINT32_MAX;
                    if (op == 0x46 && value.bits >= 0x80) value.bits |= 0xffffff00u;
                    if (op == 0x48 && value.bits >= 0x8000) value.bits |= 0xffff0000u;
                }
                push(value);
                break;
            }
            case 0x51: case 0x52: {
                const auto value = pop();
                reject(op == 0x51 ? value.tag == Tag::Text || value.tag == Tag::Object ||
                                    value.tag == Tag::Null || value.tag == Tag::DecimalBox :
                                    value.tag == Tag::Number && value.bits <= 255);
                reference(pop()) = value;
                break;
            }
            case 0x58: case 0x60: case 0x62: {
                const auto right = pop();
                auto left = pop();
                reject(left.tag == Tag::Number && right.tag == Tag::Number);
                if (op == 0x58) left.bits += right.bits;
                else if (op == 0x60) left.bits |= right.bits;
                else left.bits <<= right.bits & (left.wide ? 63u : 31u);
                if (!left.wide) left.bits &= UINT32_MAX;
                push(left);
                break;
            }
            case 0x59: case 0x5f: case 0xfe01: case 0xfe03: {
                const auto right = pop(), left = pop();
                if (op == 0x59) push({static_cast<uint32_t>(left.bits - right.bits)});
                else if (op == 0x5f) push({left.bits & right.bits});
                else if (op == 0xfe01) push({left.bits == right.bits});
                else push({left.bits > right.bits});
                break;
            }
            case 0x69: push({pop().bits & UINT32_MAX}); break;
            case 0x6a: case 0x6e: {
                auto value = pop();
                reject(value.tag == Tag::Number);
                value.bits &= UINT32_MAX;
                value.wide = true;
                if (op == 0x6a && value.bits >= 0x80000000u) value.bits |= uint64_t{UINT32_MAX} << 32;
                push(value);
                break;
            }
            case 0x72: push({index, Tag::Literal}); break;
            case 0xd2: push({pop().bits & 255u}); break;
            case 0xd3: case 0xe0: reject(height != 0); break; // retain only the symbolic address
            case 0xd8: {
                const auto right = pop(), left = pop();
                reject(left.tag == Tag::Number && right.tag == Tag::Number && right.bits &&
                       left.bits <= INT32_MAX / right.bits);
                push({left.bits * right.bits});
                break;
            }
            case 0xfe1c: {
                const auto spec = metadata::read_type_spec(core_.pe, tables, index, {0, 1});
                reject(body.argument == 10 && spec.type.kind == metadata::ElementType::MethodVar && !spec.type.variable);
                push({8});
                break;
            }
            case 0x8e: {
                const auto array = pop();
                reject(array.tag == Tag::Records || array.tag == Tag::Arguments || array.tag == Tag::Attributes);
                push({array.length});
                break;
            }
            case 0x9a: case 0xa3: {
                const auto offset = pop(), array = pop();
                reject(offset.tag == Tag::Number && offset.bits < array.length);
                if (op == 0x9a) {
                    reject(array.tag == Tag::Attributes && !offset.bits && attribute_type);
                    push({attribute_type, Tag::Attribute});
                    break;
                }
                const auto spec = metadata::read_type_spec(core_.pe, tables, index, {1, 1});
                using E = metadata::ElementType;
                reject(!spec.type.variable);
                if (array.tag == Tag::Arguments && spec.type.kind == E::MethodVar &&
                    named(body.argument, reflection_ns, "CustomAttributeTypedArgument"))
                    push({offset.bits + 1, Tag::Argument});
                else if (array.tag == Tag::Records && spec.type.kind == E::Var &&
                         named(body.argument, reflection_ns, "CustomAttributeData"))
                    push({attribute_type, Tag::Record});
                else reject(false);
                break;
            }
            case 0x74: {
                const auto item = pop();
                if (fn.token == runtime_initializer_) {
                    reject(item.tag == Tag::Type && named(index, "System", "RuntimeType"));
                } else {
                    reject(item.tag == Tag::Attribute && item.bits == attribute_type &&
                           (index == attribute_type || parent(attribute_type) == index));
                }
                push(item);
                break;
            }
            case 0x75: case 0xa5: case 0x8c: {
                const auto item = pop();
                if (index >> 24 == 27) {
                    const auto spec = metadata::read_type_spec(core_.pe, tables, index, {1, 0});
                    reject(nested_runtime(body.argument, "BoxCache") && spec.type.kind == metadata::ElementType::Var &&
                           !spec.type.variable && item.tag == Tag::BoxCache && item.bits == runtime_type);
                    push(item); // T is already a reference type in this instantiation.
                } else if (item.tag == Tag::ArgumentBox) {
                    reject(item.bits && item.bits <= argument_count && (op == 0x75 || op == 0xa5));
                    const auto type = attribute == 10 ? Kind::I64 : item.bits <= 2 ? Kind::U8 :
                        attribute == 8 ? Kind::I32 : Kind::U32;
                    if (op == 0x75) push(primitive(index) == type ? item : Cell{0, Tag::Null});
                    else {
                        reject(primitive(index) == type);
                        push({read(Request::Argument, type, item.bits - 1)});
                    }
                } else if (op == 0x8c && item.tag == Tag::Date && primitive(index) == Kind::DateTime) {
                    push({read(Request::DateBox, Kind::DateTime, item.bits), Tag::Object});
                } else if (op == 0x8c && item.tag == Tag::Decimal && primitive(index) == Kind::Decimal) {
                    push({read(Request::DecimalBox, Kind::Decimal, item.bits, item.upper), Tag::DecimalBox});
                } else if (op == 0x75) {
                    reject(named(index, "System", "RuntimeType"));
                    push(item.tag == Tag::Type ? item : Cell{0, Tag::Null});
                } else {
                    const auto actual = primitive(index);
                    reject(op == 0x8c && item.tag == Tag::Number && actual != Kind::Void &&
                           (actual == kind || kind == Kind::Object));
                    push({read(Request::Box, actual, item.bits), Tag::Object});
                }
                break;
            }
            case 0x7a: {
                const auto error = pop();
                reject(missing_ && error.tag == Tag::ArgumentException && error.bits && error.length && error.upper);
                read(Request::RaiseArgument, Kind::Void, error.bits, (error.upper << 32) | error.length);
                throw StorageError{3, "missing argument exception returned"};
            }
            case 0x7b: push(load(index, pop(), false)); break;
            case 0x7c: {
                const auto object = pop();
                const auto owner = core_.owners.at(index);
                const auto name = tables.string(tables.get(4, row(index), 1));
                if (object.tag == Tag::Auxiliary && named(owner, services_ns, "MethodTableAuxiliaryData") &&
                    name == "ExposedClassObjectRaw") {
                    registers[cache + 2] = {object.bits, Tag::Type};
                    push(address(cache + 2));
                    break;
                }
                reject(declaration && object.bits == runtime_type);
                if (object.tag == Tag::RuntimeCache && nested_runtime(owner, "RuntimeTypeCache") &&
                    name == "m_genericCache") push(address(cache + 1));
                else if (object.tag == Tag::Allocation && named(owner, "System.Runtime.CompilerServices", "RawData") &&
                         name == "Data") push({runtime_type, Tag::Data});
                else reject(false);
                break;
            }
            case 0x7d: { const auto value = pop(); store(index, pop(), value); break; }
            case 0x7e: {
                const auto slot = runtime_slot(index);
                const bool empty = index >> 24 == 10 && empty_field_ && fields_.at(index) == empty_field_;
                if (!empty && slot == runtime_fields.size()) {
                    push(load(index, {}, true));
                    break;
                }
                if (empty ? !statics.empty_ready : !statics.runtime_types[slot]) {
                    const auto& init = bodies_.at(empty ? empty_initializer_ : runtime_initializer_);
                    const auto& target = *init.method;
                    reject(level < depth_ && init.service == Service::Body && target.name == ".cctor");
                    std::fill_n(registers.begin() + base + width, width, Cell{});
                    initializing_empty = empty;
                    event(fn, ins, target, "enter");
                    try {
                        recurse(recurse, init, level + 1);
                        if (empty) {
                            reject(stored_empty);
                            statics.empty_index = static_cast<uint32_t>(iterator_index.bits);
                            statics.empty_ready = true;
                        } else {
                            for (const auto type : initialized_types) reject(type != 0);
                            statics.runtime_types = initialized_types;
                        }
                    } catch (...) {
                        event(fn, ins, target, "unwind");
                        throw;
                    }
                    event(fn, ins, target, "return");
                    initializing_empty = false;
                }
                if (empty) {
                    using_empty = true;
                    iterator_array = {0, Tag::Null};
                    iterator_end = {};
                    iterator_index = {statics.empty_index};
                    push({1, Tag::Iterator});
                } else push({statics.runtime_types[slot], Tag::Type});
                break;
            }
            case 0x80: {
                const auto value = pop();
                if (fn.token == empty_initializer_) {
                    reject(initializing_empty && !stored_empty && index >> 24 == 10 &&
                           fields_.at(index) == empty_field_ && value.tag == Tag::Iterator &&
                           iterator_array.tag == Tag::Null && !iterator_end.bits);
                    stored_empty = true;
                } else {
                    const auto slot = runtime_slot(index);
                    reject(fn.token == runtime_initializer_ && slot < runtime_fields.size() &&
                           !initialized_types[slot] && value.tag == Tag::Type && value.bits <= UINT32_MAX);
                    initialized_types[slot] = static_cast<uint32_t>(value.bits);
                }
                break;
            }
            case 0xd0: {
                auto type = index;
                if (index >> 24 == 27) {
                    const auto spec = metadata::read_type_spec(core_.pe, tables, index, {0, 1});
                    reject(body.argument && spec.type.kind == metadata::ElementType::MethodVar && !spec.type.variable);
                    type = body.argument;
                }
                reject((type >> 24) == 2);
                push({type, Tag::Handle});
                break;
            }
            case 0x28: case 0x6f: case 0x73: {
                const auto it = bodies_.find(index);
                if (it == bodies_.end()) throw StorageError{5, "unprojected parameter default dependency"};
                const auto& child = it->second;
                const auto& target = *child.method;
                const bool construct = op == 0x73;
                const bool instance = !(target.flags & 16u);
                const bool base_ctor = op == 0x28 && fn.name == ".ctor" && target.name == ".ctor";
                reject(level < depth_ && (construct || base_ctor) == (target.name == ".ctor") &&
                       (op != 0x6f || instance) && target.parameter_count < 8);
                const auto next = base + width;
                std::fill_n(registers.begin() + next, width, Cell{});
                for (size_t i = target.parameter_count; i; --i)
                    registers[next + i - 1 + instance] = pop();
                if (instance) registers[next] = construct ? address(next + 16) : pop();
                if (missing_ && construct && target.type == "System.ArgumentException")
                    registers[next + 16] = {0, Tag::ArgumentException};
                const bool service = child.service != Service::Body && child.service != Service::Move;
                event(fn, ins, target, service ? "service" : "enter");
                Cell result;
                try {
                    result = recurse(recurse, child, level + 1);
                } catch (...) {
                    if (!service) event(fn, ins, target, "unwind");
                    throw;
                }
                if (!service) event(fn, ins, target, "return");
                if (child.service == Service::Attributes && result.length) {
                    // The provider materializes only matching records. Invoke
                    // the resolved .ctor, including its managed base chain.
                    const auto& ctor = bodies_.at(ctor_key);
                    reject(ctor.service == Service::Body && argument_count < 8);
                    std::fill_n(registers.begin() + next, width, Cell{});
                    registers[next] = {attribute_type, Tag::Attribute};
                    for (uint32_t i = 0; i < argument_count; ++i)
                        registers[next + 1 + i] = {read(Request::Argument, Kind::Void, i)};
                    event(fn, ins, *ctor.method, "enter");
                    try {
                        recurse(recurse, ctor, level + 1);
                    } catch (...) {
                        event(fn, ins, *ctor.method, "unwind");
                        throw;
                    }
                    event(fn, ins, *ctor.method, "return");
                }
                if (construct && !service) result = registers[next + 16];
                const auto* sig = image().bytes.data() + target.signature_offset;
                if (construct || sig[(sig[0] & 16u) ? 3 : 2] != 1) push(result);
                break;
            }
            default: throw StorageError{5, "unprojected parameter default opcode"};
            }
            } catch (...) {
                if (pc <= cleanup.begin || pc > cleanup.end || pending) throw;
                pending = std::current_exception();
                height = 0;
                pc = cleanup.handler;
            }
        }
        throw StorageError{3, "parameter default body falls through"};
    };
    registers[0] = {receiver.bits, Tag::Parameter};
    if (missing_) registers[1] = {runtime_type, Tag::Type};
    const auto result = run(run, bodies_.at(key_), 0);
    if (entry().name == "get_HasDefaultValue") {
        reject(result.tag == Tag::Number && result.bits <= 1);
        return Value::number(static_cast<int32_t>(result.bits));
    }
    if (result.tag == Tag::DecimalBox) return Value{static_cast<uint32_t>(result.bits), Kind::BoxedDecimal};
    reject(result.tag == Tag::Object || result.tag == Tag::Text || result.tag == Tag::Null);
    return Value{static_cast<uint32_t>(result.bits), result.tag == Tag::Text ? Kind::String :
                 result.tag == Tag::Null ? Kind::Null : Kind::Object};
}

}  // namespace novaclr::vm::typed

#endif
