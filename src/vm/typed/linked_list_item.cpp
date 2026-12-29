#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_string_reader.h"
#include "vm/typed/linked_queue.h"
#include "vm/typed/linked_builder_append.h"
#include "vm/typed/linked_string_writer.h"
#include "vm/typed/linked_sorted_list.h"
#include "vm/typed/linked_array_stores.h"
#include "vm/typed/linked_text_move.h"

#include "interp/arithmetic.h"
#include "metadata/generic_constraints.h"
#include "metadata/type_spec.h"
#include "metadata/user_string.h"
#include "vm/typed/linked_byte_move.h"
#include "vm/typed/linked_value_array.h"
#include "vm/typed/linked_array_fill.h"
#include "vm/typed/linked_buffered_stream.h"
#include "vm/typed/struct_array_boxes.h"
#include "vm/typed/array_bind.h"
#include "vm/typed/array_statics.h"
#include "vm/typed/linked_time_comparer.h"
#include "vm/typed/numbers.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/strings.h"
#include "vm/typed/values.h"
#include "vm/typed/linked_list_add.h"
#include "vm/typed/linked_list_capacity.h"
#include "vm/typed/linked_resource.h"
#include "vm/typed/linked_format.h"
#include "vm/typed/list_value.h"
#include "vm/typed/list_interface.h"
#include "vm/typed/runtime_helper.h"
#include "vm/typed/storage.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <exception>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace novaclr::vm::typed {
namespace {
using E = metadata::ElementType;
constexpr uint32_t mask = 0xffffffu;
constexpr uint32_t stack_limit = 8;

void require(bool condition, const char* reason) {
    if (!condition) throw metadata::ParseError{5, 0, reason};
}

const Method& definition(const Module& core, uint32_t token) {
    const auto row = token & mask;
    require(token >> 24 == 6 && row && row <= core.image.methods.size(), "expected list MethodDef");
    const auto& method = core.image.methods[row - 1];
    const auto& t = core.tables;
    const auto blob = t.blob(t.get(6, row, 4));
    require(method.token == token && t.get(6, row, 0) == method.rva &&
            t.get(6, row, 1) == method.impl_flags && t.get(6, row, 2) == method.flags &&
            t.string(t.get(6, row, 3)) == method.name && blob.offset == method.signature_offset &&
            blob.size == method.signature_size, "list MethodDef metadata mismatch");
    return method;
}

const Method& helper(const Module& core, uint32_t token) {
    const auto& method = definition(core, token);
    const auto owner = core.owners.at(token);
    const auto& cls = core.classes.at(owner);
    const auto& t = core.tables;
    const auto sig = metadata::MethodSignatureReader(core.pe, t).read(token);
    require(!cls.generic && !cls.enclosing && t.string(t.get(2, owner & mask, 1)) == "ThrowHelper" &&
            t.string(t.get(2, owner & mask, 2)) == "System" && linked_static_body(method) &&
            method.name == "ThrowArgumentOutOfRange_IndexMustBeLessException" &&
            method.flags == 0x93 && !sig.generic_arity && !sig.signature.calling_convention &&
            sig.signature.children.size() == 1 && sig.signature.children.front().kind == E::Void,
            "unsupported list exception helper");
    return method;
}

bool variable(const metadata::TypeNode& type) {
    return type.kind == E::Var && !type.variable;
}

bool array_field(const Module& core, uint32_t token, uint32_t size_token) {
    // linked_list_load has already verified the List<!0> TypeSpec and
    // complete instance layout. Require the exact same parent for _items.
    const auto& t = core.tables;
    const auto row = token & mask;
    if (token >> 24 != 10 || !row || row > t.count(10) ||
        t.get(10, row, 0) != t.get(10, size_token & mask, 0) || t.string(t.get(10, row, 1)) != "_items")
        return false;
    const auto blob = t.blob(t.get(10, row, 2));
    constexpr std::array<uint8_t, 4> signature{6, 0x1d, 0x13, 0};
    return blob.size == signature.size() &&
           std::equal(signature.begin(), signature.end(), core.image.bytes.data() + blob.offset);
}

enum class Slot { This, Index, Count, Items, Value };
enum class Guard { None, InRange, OutOfRange };
}  // namespace

// The helper is a closed static method. Its switch selectors are
// immutable ldc.i4 arguments, never caller data. Walk that path once at
// binding, then execute the same IL against the sealed edges on each throw.
// No unvisited switch arm is an admissible new entry or runtime target.
struct LinkedListItem::Run {
    const LinkedListItem& plan;
    const Module* core;
    LinkedListItem* binder;
    interp::Result& result;
    const interp::Options& options;
    Trace* trace;

    enum class Tag { None, Number, Parameter, Key, Message, Error };
    struct Value {
        Tag tag = Tag::None;
        uint32_t bits = 0;
    };

    static bool system_type(const Module& module, uint32_t type, std::string_view name) {
        const auto cls = module.classes.find(type);
        return cls != module.classes.end() && !cls->second.generic && !cls->second.enclosing &&
               module.tables.string(module.tables.get(2, type & mask, 2)) == "System" &&
               module.tables.string(module.tables.get(2, type & mask, 1)) == name;
    }

    void bind(Body id, const Method& method) {
        const auto& t = core->tables;
        const auto owner = core->owners.at(method.token);
        const auto sig = metadata::MethodSignatureReader(core->pe, t).read(method.token);
        const auto& args = sig.signature.children;
        const auto enumeration = [&](size_t i, std::string_view name) {
            return args[i].kind == E::ValueType && system_type(*core, args[i].type_token, name) &&
                   system_type(*core, core->classes.at(args[i].type_token).base, "Enum");
        };
        require(!sig.generic_arity && !args.empty() && method.parameter_count + 1u == args.size() &&
                sig.signature.calling_convention == (id == Construct || id == NullCtor ? 0x20 : 0) &&
                (id == Construct || id == NullCtor ? !(method.impl_flags & ~0x0348u) : linked_static_body(method)),
                "invalid list exception call signature");
        const bool message = plan.message_only();
        const auto exception = message ? "ArgumentException" : "ArgumentOutOfRangeException";
        const auto type = id == NullCtor ? "ArgumentNullException" : id == Construct ? exception :
                          id == Getter || id == Lookup ? "SR" : "ThrowHelper";
        require(system_type(*core, owner, type), "wrong list exception owner");
        switch (id) {
        case Throw:
            require(&method == plan.helper_, "invalid list throw entry");
            if (message)
                require(method.flags == 0x93 && args.size() == 2 && args[0].kind == E::Void &&
                        enumeration(1, "ExceptionResource"), "invalid argument exception selector");
            if (plan.access_ == Access::Insert || method.parameter_count == 2)
                require(method.name == "ThrowArgumentOutOfRangeException" && method.flags == 0x93 &&
                        args.size() == 3 && args[0].kind == E::Void && enumeration(1, "ExceptionArgument") &&
                        enumeration(2, "ExceptionResource"), "invalid insertion exception signature");
            if (plan.range())
                require(method.name == "ThrowArgumentOutOfRange_IndexMustBeLessOrEqualException" &&
                        method.flags == 0x93 && args.size() == 1 && args[0].kind == E::Void,
                        "invalid range insertion exception signature");
            break;
        case NullThrow:
            require(&method == plan.null_helper_ && method.name == "ThrowArgumentNullException" &&
                    method.flags == 0x93 && args.size() == 2 && args[0].kind == E::Void &&
                    enumeration(1, "ExceptionArgument"), "invalid collection exception signature");
            break;
        case NullCtor:
            require(method.flags == 0x1886 && method.name == ".ctor" && method.il_size &&
                    args.size() == 2 && args[0].kind == E::Void && args[1].kind == E::String &&
                    (binder->null_reason_ = exception_reason(method.type)) != nullptr,
                    "invalid collection exception constructor");
            break;
        case Factory:
            require(method.flags == 0x91 && method.name ==
                    (message ? "GetArgumentException" : "GetArgumentOutOfRangeException") &&
                    args.size() == (message ? 2u : 3u) && args[0].kind == E::Class &&
                    system_type(*core, args[0].type_token, exception) &&
                    (message || enumeration(1, "ExceptionArgument")) &&
                    enumeration(message ? 1 : 2, "ExceptionResource"), "invalid exception factory");
            break;
        case Argument: case NullArgument: case Resource:
            require(method.flags == 0x91 && method.name == (id != Resource ? "GetArgumentName" : "GetResourceString") &&
                    args.size() == 2 && args[0].kind == E::String &&
                    enumeration(1, id != Resource ? "ExceptionArgument" : "ExceptionResource"),
                    "invalid exception selector");
            break;
        case Getter:
            require(method.flags == 0x893 && method.name.compare(0, 4, "get_") == 0 &&
                    args.size() == 1 && args[0].kind == E::String, "invalid exception resource getter");
            break;
        case Lookup:
            require(method.flags == 0x93 && method.name == "GetResourceString" && args.size() == 2 &&
                    args[0].kind == E::String && args[1].kind == E::String, "invalid exception resource service");
            break;
        case Construct:
            require(method.flags == 0x1886 && method.name == ".ctor" && method.il_size &&
                    args.size() == (message ? 2u : 3u) && args[0].kind == E::Void && args[1].kind == E::String &&
                    (message || args[2].kind == E::String) &&
                    (binder->reason_ = exception_reason(method.type)) != nullptr,
                    "invalid range exception constructor");
            break;
        default: require(false, "unsupported list helper");
        }
        if (id > Count) {
            auto& service = binder->services_.at(id - Lookup);
            require(!service, "duplicate list exception service");
            service = &method;
            return;
        }
        auto& fn = binder->functions_.at(id);
        const auto header = core->pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                  {t.count(1), t.count(2), t.count(27)});
        require(!fn.method && !header.has_sections && !method.has_sections && header.il.offset == method.il_offset &&
                header.il.size == method.il_size && method.il_size && method.il_size <= 2048 &&
                !header.local_signature && !method.local_signature && !method.local_count &&
                header.max_stack == method.max_stack && method.max_stack <= stack_limit,
                "invalid list helper frame");
        fn.method = &method;
        fn.origin = &core->image;
        fn.owner = owner;
        decode(*core, fn);
    }

    void event(const Method& caller, const Instruction& site, const Method& callee, const char* kind) {
        if (trace) trace->at(trace->used++) = {&caller, &site, &callee, kind};
    }

    Value fail(int32_t status, const Method& method, uint32_t il, const char* reason) {
        result.status = status;
        result.reason = reason;
        result.method = &method;
        result.image = &plan.image();
        result.il_offset = il;
        return {};
    }

    Value call(const Method& caller, const Instruction& site, Body id, uint32_t depth,
               Value first, Value second) {
        if (binder) bind(id, definition(*core, site.operand));
        const auto& method = *plan.functions_.at(id).method;
        require(method.token == site.operand, "changed list exception target");
        if (depth >= options.max_depth) return fail(7, caller, site.il, "list call depth");
        const ir::Instruction instruction{ir::Op::Call, site.il, 0, 0, method.parameter_count, id, site.operand};
        if (options.on_safepoint) options.on_safepoint(options.user, caller, instruction, depth);
        if (options.on_call) options.on_call(options.user, caller, instruction, method);
        event(caller, site, method, "enter");
        if (options.on_enter) options.on_enter(options.user, method, depth + 1);
        const auto value = run(id, depth + 1, first, second);
        if (!result.status || result.status == 6) event(caller, site, method, result.status ? "unwind" : "return");
        return value;
    }

    Value run(Body id, uint32_t depth, Value first, Value second) {
        const auto& fn = plan.functions_[id];
        const auto& method = *fn.method;
        std::array<Value, stack_limit> stack{};
        size_t top = 0;
        const auto push = [&](Value value) {
            require(top < method.max_stack && value.tag != Tag::None, "invalid list helper push");
            stack[top++] = value;
        };
        const auto pop = [&](Tag tag) {
            require(top && stack[top - 1].tag == tag, "invalid list helper pop");
            return stack[--top];
        };
        size_t pc = 0;
        while (pc < fn.code.size()) {
            const auto& ins = fn.code[pc++];
            if (result.steps >= options.budget) return fail(7, method, ins.il, "list instruction budget");
            ++result.steps;
            require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                    "unsupported list helper prefix");
            switch (ins.op) {
            case 0x02: push(first); break;
            case 0x03: push(second); break;
            case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a:
            case 0x1b: case 0x1c: case 0x1d: case 0x1e: case 0x1f: case 0x20:
                require(id == Throw, "unexpected list helper constant");
                push({Tag::Number, ins.operand});
                break;
            case 0x45: {
                const auto selector = pop(Tag::Number).bits;
                require((id == Argument || id == NullArgument || id == Resource) && selector < ins.targets.size() &&
                        ins.targets[selector] >= pc, "unsupported list helper switch");
                pc = ins.targets[selector];
                break;
            }
            case 0x72:
                require(id == Argument || id == NullArgument || id == Getter, "unexpected list helper string");
                if (binder) {
                    auto& literal = id == NullArgument ? binder->null_parameter_ :
                                    id == Argument ? binder->parameter_ : binder->key_;
                    require(literal.empty(), "ambiguous list helper literal");
                    literal = metadata::UserStringHeap(core->pe).read(ins.operand, method.il_offset + ins.il + 1, 1024);
                    require(!literal.empty(), "empty list helper literal");
                }
                push({id == Getter ? Tag::Key : Tag::Parameter});
                break;
            case 0x73: case 0x28: {
                if (ins.op == 0x73 || id == Getter) {
                    const auto service = id == NullThrow ? NullCtor : ins.op == 0x73 ? Construct : Lookup;
                    require(service == NullCtor || (service == Construct && id == Factory) ||
                            (service == Lookup && id == Getter),
                            "unexpected list helper service");
                    if (binder) bind(service, definition(*core, ins.operand));
                    const auto& target = *plan.services_.at(service - Lookup);
                    require(target.token == ins.operand, "changed list helper service");
                    event(method, ins, target, "service");
                    if (service == Lookup) {
                        pop(Tag::Key);
                        if (binder) {
                            try {
                                binder->message_ = linked_resource(*core, plan.key_);
                            } catch (const StorageError& e) {
                                throw metadata::ParseError{e.status, 0, e.reason};
                            }
                        }
                        push({Tag::Message});
                    } else {
                        if (service != NullCtor) pop(Tag::Message);
                        if (service == NullCtor || !plan.message_only()) pop(Tag::Parameter);
                        push({Tag::Error});
                    }
                    break;
                }
                Value value;
                if (id == NullThrow) {
                    value = call(method, ins, NullArgument, depth, pop(Tag::Number), {});
                } else if (id == Throw) {
                    const auto resource = pop(Tag::Number);
                    if (plan.message_only()) value = call(method, ins, Factory, depth, resource, {});
                    else value = call(method, ins, Factory, depth, pop(Tag::Number), resource);
                } else if (id == Factory) {
                    const auto& child = binder ? definition(*core, ins.operand) :
                                        plan.image().methods.at((ins.operand & mask) - 1);
                    const auto callee = child.name == "GetArgumentName" ? Argument : Resource;
                    value = call(method, ins, callee, depth, pop(Tag::Number), {});
                } else {
                    require(id == Resource, "unexpected list exception call");
                    value = call(method, ins, Getter, depth, {}, {});
                }
                if (result.status) return {};
                push(value);
                break;
            }
            case 0x2a: {
                const auto value = pop(id == Factory ? Tag::Error :
                                       id == Argument || id == NullArgument ? Tag::Parameter : Tag::Message);
                require(!top && id != Throw && id != NullThrow, "invalid list helper return");
                return value;
            }
            case 0x7a:
                pop(Tag::Error);
                require(!top && ((id == Throw && plan.reason_) || (id == NullThrow && plan.null_reason_)),
                        "invalid list helper throw");
                event(method, ins, method, "throw");
                return fail(6, method, ins.il, id == NullThrow ? plan.null_reason_ : plan.reason_);
            default: throw metadata::ParseError{5, 0, "unsupported list helper instruction"};
            }
        }
        throw metadata::ParseError{5, 0, "missing list helper terminator"};
    }
};

#include "vm/typed/linked_list_move.inc"
#include "vm/typed/linked_byte_move.inc"
#include "vm/typed/linked_value_array.inc"
#include "vm/typed/linked_array_fill.inc"

LinkedTextMove::LinkedTextMove(const Module& core, const Method& caller, const Instruction& site)
    : caller_(&caller), site_(&site) {
    auto plan = std::make_shared<Plan>();
    Plan::Binder binder(*plan, core);
    const auto move = binder.edge(site.operand);
    require(site.op == 0x28 && move.op == Plan::Move, "unexpected text move method");
    interp::Options options;
    interp::Result result;
    Plan::Execution execution{*plan, &binder, nullptr, {}, {}, result, options, nullptr};
    execution.start_bytes(caller, site, 1, 0, 0, 0);
    require(!result.status && plan->bodies[Plan::Pin].method && plan->bodies[Plan::Alignment].method,
            "incomplete text move graph");
    plan_ = std::move(plan);
}

LinkedTextMove::LinkedTextMove(const Module& core, const Method& caller, const Instruction& site,
                               const Method& copy)
    : caller_(&caller), site_(&site) {
    // The caller has resolved the exact local Array.Copy prefix overload.
    // Keep both the site and MethodDef tied to that image when entering IL.
    require(site.op == 0x28 && &definition(core, site.operand) == &copy && copy.name == "Copy" &&
            copy.type == "System.Array" && copy.parameter_count == 3, "unexpected text copy method");
    auto plan = std::make_shared<Plan>();
    plan->bind(core, caller, site, copy, Plan::Prefix);
    plan_ = std::move(plan);
}

size_t LinkedTextMove::bytes() const { return plan_->bytes(); }

void LinkedTextMove::execute(const Method& caller, const Instruction& site, uint32_t depth,
                             std::u16string_view source, size_t first, std::u16string& target, size_t last,
                             size_t bytes, const interp::Options& options, interp::Result& result,
                             LinkedListItem::Trace* trace) const {
    // A borrowed window may start inside its owner's storage. Validate
    // disjoint ranges before projecting either endpoint to bytes.
    const std::less<const char16_t*> before;
    const bool separate = source.empty() || target.empty() ||
        !before(source.data(), target.data() + target.size()) ||
        !before(target.data(), source.data() + source.size());
    require(&caller == caller_ && &site == site_ && source.data() != target.data() && separate,
            "invalid text move site");
    const size_t src = source.size() * sizeof(char16_t);
    const size_t dst = target.size() * sizeof(char16_t);
    require(first <= src && bytes <= src - first && last <= dst && bytes <= dst - last,
            "invalid text move range");
    Plan::Execution execution{*plan_, nullptr, nullptr, {}, {}, result, options, trace};
    execution.source.text = &source;
    execution.destination.writable = &target;
    if (plan_->bodies[Plan::Prefix].method) {
        require(!first && !last && bytes % sizeof(char16_t) == 0 && bytes / sizeof(char16_t) <= INT32_MAX,
                "invalid text prefix range");
        execution.source.stride = execution.destination.stride = sizeof(char16_t);
        execution.start(caller, site, 0, 0, static_cast<uint32_t>(bytes / sizeof(char16_t)), depth, Plan::Prefix);
    } else {
        execution.start_bytes(caller, site, depth, first, last, bytes);
    }
}

#include "vm/typed/linked_list_capacity.inc"
#include "vm/typed/linked_list_insert.inc"
#include "vm/typed/linked_list_search.inc"

size_t LinkedListItem::bytes() const {
    if (search_) return search_->bytes();
    size_t total = target().il_size;
    for (const auto& fn : functions_) if (fn.method) total += fn.method->il_size;
    return total + (array_move_ ? array_move_->bytes() : 0) + (insertion_ ? insertion_->bytes() : 0);
}

#include "vm/typed/linked_list_write.inc"

LinkedListItem::LinkedListItem(const Module& core, const LinkedTarget& closed) {
    const auto* selected = closed.method;
    if (selected && (selected->name == "IndexOf" || selected->name == "LastIndexOf" ||
                     selected->name == "Contains" || selected->name == "Remove" ||
                     selected->name == "RemoveRange" || selected->name == "Reverse")) {
        if (!closed.arguments.declaring.empty()) element_ = closed.arguments.declaring.front();
        search_ = std::make_shared<Search>(core, *this, closed);
        return;
    }
    require(linked_core_module(core) && closed.image == &core.image && !closed.inherited && closed.method &&
            &definition(core, closed.method->token) == closed.method &&
            closed.arguments.declaring.size() == 1 && closed.arguments.method.empty() &&
            closed.arguments.enum_types.empty(),
            "expected closed List<T> instance");
    element_ = closed.arguments.declaring.front();
    const auto value_kind = closed_list_value_kind(element_);
    require(value_kind != Kind::Void, "unsupported closed List<T> element");
    const auto& method = *closed.method;
    const auto& t = core.tables;
    const auto owner = core.owners.at(method.token);
    metadata::MethodSignatureReader reader(core.pe, t);
    const auto sig = reader.read(method.token);
    const auto& args = sig.signature.children;
    require(!(method.impl_flags & ~0x0348u) && reader.type_arity(owner) == 1 && !sig.generic_arity &&
            sig.signature.calling_convention == 0x20 && method.parameter_count + 1u == args.size(),
            "unsupported list method signature");
    const Type integer_type{Kind::I32};
    const Type value_type{value_kind};
    if (method.name == "get_Item" && method.flags == 0x9e6 && args.size() == 2 &&
        variable(args[0]) && args[1].kind == E::I4) {
        body_.signature = {value_type, {integer_type}, true};
    } else if (method.name == "set_Item" && method.flags == 0x9e6 && args.size() == 3 &&
               args[0].kind == E::Void && args[1].kind == E::I4 && variable(args[2])) {
        access_ = Access::Set;
        body_.signature = {{}, {integer_type, value_type}, true};
    } else if (element_ == 8 && method.name == "Insert" && method.flags == 0x1e6 && args.size() == 3 &&
               args[0].kind == E::Void && args[1].kind == E::I4 && variable(args[2])) {
        access_ = Access::Insert;
        body_.signature = {{}, {integer_type, integer_type}, true};
    } else if (element_ == 8 && method.name == "AddRange" && method.flags == 0x86 && args.size() == 2 &&
               args[0].kind == E::Void && Insertion::sequence(core, args[1], "IEnumerable`1")) {
        access_ = Access::AddRange;
        body_.signature = {{}, {{Kind::IntEnumerable}}, true};
    } else if (element_ == 8 && method.name == "InsertRange" && method.flags == 0x86 && args.size() == 3 &&
               args[0].kind == E::Void && args[1].kind == E::I4 &&
               Insertion::sequence(core, args[2], "IEnumerable`1")) {
        access_ = Access::InsertRange;
        body_.signature = {{}, {integer_type, {Kind::IntEnumerable}}, true};
    } else if (element_ == 8 && method.name == "RemoveAt" && method.flags == 0x1e6 && args.size() == 2 &&
               args[0].kind == E::Void && args[1].kind == E::I4) {
        access_ = Access::Remove;
        body_.signature = {{}, {integer_type}, true};
    } else if (element_ == 8 && method.name == "Clear" && method.flags == 0x1e6 && args.size() == 1 && args[0].kind == E::Void) {
        access_ = Access::Clear;
        body_.signature = {{}, {}, true};
    } else {
        throw metadata::ParseError{5, 0, "unsupported list operation"};
    }
    metadata::TypeNode item_arg;
    item_arg.kind = static_cast<E>(element_);
    metadata::validate_generic_constraints(core.pe, t, owner, {item_arg});
    if (access_ == Access::Insert || range()) {
        insertion_ = std::make_shared<Insertion>(core, *this, method, owner);
        return;
    }
    const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                            {t.count(1), t.count(2), t.count(27)});
    require(!header.has_sections && !method.has_sections && header.il.offset == method.il_offset &&
            header.il.size == method.il_size && method.il_size && method.il_size <= 256 &&
            header.local_signature == method.local_signature && method.local_count <= 1 &&
            header.max_stack == method.max_stack && method.max_stack <= stack_limit, "unsupported list frame");
    body_.method = &method;
    body_.origin = &core.image;
    body_.owner = owner;
    if (method.local_signature) {
        const auto blob = t.blob(t.get(17, method.local_signature & mask, 0));
        const auto locals = metadata::decode_local_signature_tree(core.image.bytes.data() + blob.offset,
            blob.size, blob.offset, {t.count(2), t.count(1), 1, 0});
        require(locals.size() == 1 && ((access_ == Access::Clear && locals[0].kind == E::I4) ||
                (access_ == Access::Remove && variable(locals[0]))), "unexpected list local");
        body_.locals.push_back(integer_type);
    }
    require(body_.locals.size() == method.local_count, "list local count mismatch");
    decode(core, body_);
    if (writes()) {
        bind_write(core);
        return;
    }

    // The supported graph has one unsigned comparison, two disjoint
    // successors and no live array references across a call or a branch.
    std::array<Slot, stack_limit> stack{};
    size_t top = 0;
    const auto push = [&](Slot slot) {
        require(top < method.max_stack, "list stack overflow");
        stack[top++] = slot;
    };
    const auto pop = [&](Slot slot) {
        require(top && stack[--top] == slot, "list stack mismatch");
    };
    Guard guard = Guard::None;
    size_t destination = 0;
    bool terminal = false;
    const Instruction* helper_site = nullptr;
    for (size_t pc = 0; pc < body_.code.size(); ++pc) {
        const auto& ins = body_.code[pc];
        require(!ins.constraint && !ins.tail && !ins.alignment && !ins.read_only && !ins.is_volatile,
                "unexpected list prefix");
        if (destination && pc == destination) {
            require(terminal && guard == Guard::OutOfRange && !top, "invalid list branch join");
            guard = Guard::InRange;
            terminal = false;
        }
        require(!terminal, "unreachable list instruction");
        switch (ins.op) {
        case 0x00: break;
        case 0x02: push(Slot::This); break;
        case 0x03: push(Slot::Index); break;
        case 0x7b:
            pop(Slot::This);
            if (guard == Guard::None) {
                require(!size_field_ && linked_list_load(core, method, ins.il, LinkedField::ListSize),
                        "unsupported list size field");
                size_field_ = ins.operand;
                push(Slot::Count);
            } else {
                require(guard == Guard::InRange && !items_field_ && array_field(core, ins.operand, size_field_),
                        "unsupported list array field");
                items_field_ = ins.operand;
                push(Slot::Items);
            }
            break;
        case 0x37: case 0x44: // blt.un.s, blt.un
            pop(Slot::Count);
            pop(Slot::Index);
            require(!top && guard == Guard::None && ins.target > pc + 1 && ins.target < body_.code.size(),
                    "invalid list bounds branch");
            destination = ins.target;
            guard = Guard::OutOfRange;
            break;
        case 0x28:
            require(!top && guard == Guard::OutOfRange && !helper_, "unexpected list helper call");
            helper_ = &helper(core, ins.operand);
            helper_site = &ins;
            terminal = true;
            break;
        case 0xa3:
            pop(Slot::Index);
            pop(Slot::Items);
            require(guard == Guard::InRange && variable(metadata::read_type_spec(core.pe, t, ins.operand, {1, 0}).type),
                    "unsupported list array element");
            push(Slot::Value);
            break;
        case 0x2a:
            pop(Slot::Value);
            require(!top && guard == Guard::InRange, "invalid list return");
            terminal = true;
            break;
        default: throw metadata::ParseError{5, 0, "unsupported list indexer instruction"};
        }
    }
    require(terminal && guard == Guard::InRange && helper_site, "incomplete list indexer graph");
    interp::Result checked;
    const interp::Options options;
    Run{*this, &core, this, checked, options, nullptr}.call(method, *helper_site, Throw, 1, {}, {});
    require(checked.status == 6 && checked.method == helper_ && services_[0] && services_[1] &&
            std::all_of(functions_.begin(), functions_.begin() + NullThrow, [](const auto& fn) { return fn.method; }),
            "incomplete list exception graph");
}

interp::Result LinkedListItem::execute_bounds(const Method& caller, const Instruction& site,
                                               const interp::Options& options, Trace* trace) const {
    const auto rid = caller.token & mask;
    require(!writes() && !search() && helper_ && site.op == 0x28 && site.operand == helper_->token &&
            caller.token >> 24 == 6 && rid && rid <= image().methods.size() && &image().methods[rid - 1] == &caller &&
            caller.type == "System.SZArrayHelper" && caller.name == "get_Item", "invalid shared index helper");
    if (trace) trace->used = 0;
    interp::Result result;
    Run{*this, nullptr, nullptr, result, options, trace}.call(caller, site, Throw, 1, {}, {});
    return result;
}

interp::Result LinkedListItem::execute(const IntLists& lists, uint32_t receiver,
                                       int32_t index, const interp::Options& options, Trace* trace) const {
    uint64_t out = 0;
    auto result = execute_value(lists, receiver, index, out, options, trace);
    if (!result.status) result.value = static_cast<int32_t>(out);
    return result;
}

interp::Result LinkedListItem::execute_value(const IntLists& lists, uint32_t receiver,
                                             int32_t index, uint64_t& out,
                                             const interp::Options& options, Trace* trace) const {
    out = 0;
    if (trace) trace->used = 0;
    interp::Result result;
    const auto fail = [&](int32_t status, uint32_t il, const char* reason) {
        result.status = status;
        result.il_offset = il;
        result.reason = reason;
        result.method = &target();
        result.image = &image();
        return result;
    };
    if (writes() || search()) return fail(3, 0, "write plan used as list reader");
    const auto words = closed_list_words(element_);
    if (!words) return fail(3, 0, "invalid list element width");
    try {
        // Validate identity and representation, retaining no borrow across entry.
        lists.items(receiver, element_);
    } catch (const StorageError&) {
        return fail(3, 0, "invalid list projection");
    }
    if (!options.max_depth) return fail(7, 0, "list call depth");
    if (options.on_enter) options.on_enter(options.user, target(), 1);

    // Slot kinds were proven at bind time. A receiver or array slot has
    // only one possible referent and never stores a C++ pointer.
    std::array<uint64_t, stack_limit> stack{};
    size_t top = 0;
    size_t pc = 0;
    while (pc < body_.code.size()) {
        const auto& ins = body_.code[pc++];
        if (result.steps >= options.budget) return fail(7, ins.il, "list instruction budget");
        ++result.steps;
        switch (ins.op) {
        case 0x00: break;
        case 0x02: stack[top++] = 0; break;
        case 0x03: stack[top++] = static_cast<uint32_t>(index); break;
        case 0x7b:
            stack[top - 1] = ins.operand == size_field_ ? static_cast<uint32_t>(lists.length(receiver)) : 0u;
            break;
        case 0x37: case 0x44: {
            const auto right = static_cast<uint32_t>(stack[--top]);
            const auto left = static_cast<uint32_t>(stack[--top]);
            if (left < right) pc = ins.target;
            break;
        }
        case 0x28:
            Run{*this, nullptr, nullptr, result, options, trace}.call(target(), ins, Throw, 1, {}, {});
            return result;
        case 0xa3: {
            const auto at = static_cast<uint32_t>(stack[--top]);
            const auto& items = lists.items(receiver, element_);
            if (at >= items.size() / words) return fail(6, ins.il, "System.IndexOutOfRangeException");
            uint64_t loaded = 0;
            if (words == 2) std::memcpy(&loaded, items.data() + at * words, sizeof(loaded));
            else loaded = static_cast<uint32_t>(items[at]);
            stack[top - 1] = loaded;
            break;
        }
        case 0x2a:
            out = stack[--top];
            result.value = static_cast<int32_t>(out);
            return result;
        default: return fail(3, ins.il, "invalid list indexer plan");
        }
    }
    return fail(3, static_cast<uint32_t>(target().il_size), "missing list indexer return");
}

#include "vm/typed/linked_string_reader.inc"

#include "vm/typed/linked_queue.inc"

#include "vm/typed/linked_string_writer.inc"

#include "vm/typed/linked_sorted_list.inc"

#include "vm/typed/linked_buffered_stream.inc"

}  // namespace novaclr::vm::typed
