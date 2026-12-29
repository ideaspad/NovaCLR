// Included by linked_type_test.cpp. The getter and its dependencies use
// metadata-only slots. Enum overrides also read invocation-local boxed data.
// Closed arguments are fixed at binding. Only a Comparison<T>.Invoke
// runtime slot can call application code, through the ordinary delegate VM.
namespace {
namespace comparer_init {

constexpr auto type_class = names[TypeClass - MethodTable];
constexpr auto type_handle = names[HandleType - MethodTable];
constexpr auto native_type = names[NativeType - MethodTable];
constexpr auto qtype = names[QCallType - MethodTable];
constexpr auto table_type = names[0];

enum class Action {
    Managed, Virtual, CastCache, Element, Instantiate, GetArguments, Create, CanCast, Pointer,
    EnumVirtual, TableOf, Primitive, AsBytes, AsObject, Invoke, Exception, Query, InnerDefault, InnerCompare
};
struct Contract {
    const char* type;
    const char* name;
    uint16_t flags;
    uint16_t impl;
    Pattern signature;
    Pattern locals{};
    Action action = Action::Managed;
    const char* import = nullptr;
};

const std::vector<Contract>& dependencies() {
    static const std::vector<Contract> required{
#include "vm/typed/linked_time_default_signatures.inc"
    };
    return required;
}

enum class Member { Runtime, Native, Address, Handle, Table, Flags, TypeAddress, Pointer,
                    ParentTable, Auxiliary, Exposed, Data, Backing, Comparison, Present, Payload };
struct Body {
    Function fn;
    Action action = Action::Managed;
    bool returns = false;
    uint32_t dispatch = 0;
};

struct NullableOrder {
    uint32_t payload = 0;
    std::map<uint32_t, std::unique_ptr<LinkedTypeQuery>> queries;
    std::unique_ptr<LinkedTimeDefault> getter, compare;
};

struct Program {
    const Module& core;
    TimeComparerTarget target;
    Type receiver;
    std::unique_ptr<NullableOrder> nullable;
    // Keep the constructed Nullable<U> distinct from the open definition
    // and the U descriptor, including in the persisted closed field key.
    uint32_t element_handle() const {
        return nullable ? 0xd0000000u | receiver.token : target.element_handle();
    }
    std::map<uint32_t, Body> methods;
    std::map<uint32_t, Member> fields;
    std::map<uint32_t, uint32_t> aliases;
    std::map<uint32_t, uint32_t> literals;
    std::map<const ::novaclr::vm::typed::Contract*, Bound> casts;
    const Bound* probe = nullptr;
    const Body* getter = nullptr;
    const Body* initializer = nullptr;
    const Body* constructor = nullptr;
    const Body* operation = nullptr;
    const Body* comparison = nullptr;
    Type callback;
    const Body* enum_helper = nullptr;
    const Body* primitive_hash = nullptr;
    const Body* primitive_compare = nullptr;
    uint32_t object_slot = 0;
    uint32_t variable = 0;
    uint32_t raw_as = 0;
    uint32_t field = 0;
    uint32_t closed_face = 0;
    uint8_t primitive = 0;
    uint32_t prototype = 0;
    uint32_t runtime = 0;
    uint32_t type = 0;
    uint32_t base_spec = 0;
    size_t bytes = 0;

    Program(const Module& module, const TimeComparerRequest& request, const TimeComparerTarget& selected)
        : core(module), target(selected), receiver(request.receiver) {}

    Body& add(const Method& method, bool returns, Action action = Action::Managed) {
        auto result = methods.try_emplace(method.token);
        require(result.second, "ambiguous comparer initializer method");
        auto& body = result.first->second;
        body.fn.method = &method;
        body.fn.origin = &core.image;
        body.fn.owner = core.owners.at(method.token);
        body.action = action;
        body.returns = returns;
        if (action == Action::Managed) {
            const auto& t = core.tables;
            const auto header = core.pe.method_body(method.rva, t.offset(6, method.token & mask, 0),
                                                    {t.count(1), t.count(2), t.count(27)});
            require(method.il_size && method.il_size <= 512 && method.max_stack && method.max_stack <= 16 &&
                    header.il.offset == method.il_offset && header.il.size == method.il_size &&
                    header.max_stack == method.max_stack && header.init_locals == method.init_locals &&
                    header.local_signature == method.local_signature && header.has_sections == method.has_sections &&
                    method.has_sections == (method.type == runtime_type && method.name == "MakeGenericType"),
                    "invalid comparer initializer body");
            decode(core, body.fn);
            bytes += method.il_size;
            for (const auto& ins : body.fn.code)
                require(!ins.tail && !ins.alignment && !ins.read_only &&
                        (!ins.constraint || ((target.enum_tag || primitive) && target.method && ins.op == 0x6f)) &&
                        !ins.is_volatile,
                        "unexpected comparer initializer prefix");
        }
        return body;
    }
};

struct Binder : CoreIndex {
    Program& program;

    template<class Accept>
    const Method& unique(uint32_t owner, std::string_view name, Accept accepts) const {
        const auto& t = core.tables;
        const auto row = owner & mask;
        const auto end = row < t.count(2) ? t.get(2, row + 1, 5) : t.count(6) + 1;
        const Method* found = nullptr;
        for (auto rid = t.get(2, row, 5); rid < end; ++rid) {
            if (t.string(t.get(6, rid, 3)) != name || !accepts(t.blob(t.get(6, rid, 4)))) continue;
            const auto& method = core.image.methods.at(rid - 1);
            require(!found && method.token == (0x06000000u | rid) && method.name == name &&
                    core.owners.at(method.token) == owner, "ambiguous initializer method");
            found = &method;
        }
        require(found, "missing comparer initializer dependency");
        return *found;
    }

    const Method& special(uint32_t owner, bool init, uint16_t flags) {
        const auto& m = unique(owner, init ? ".cctor" : ".ctor", [&](metadata::FileRange range) {
            return init ? Shape(core, range).end({0, 0, 1}) : Shape(core, range).end({0x20, 0, 1});
        });
        require(m.flags == flags && !m.impl_flags && !m.local_count && !m.parameter_count && !m.local_signature,
                "invalid comparer initializer signature");
        return m;
    }

    void bind_methods(const std::vector<Contract>& contracts) {
        const auto& t = core.tables;
        for (const auto& contract : contracts) {
            const auto& m = unique(type(contract.type), contract.name,
                [&](metadata::FileRange range) { return matches(range, contract.signature); });
            require(&definition(m.token) == &m && m.flags == contract.flags && m.impl_flags == contract.impl,
                    "invalid comparer reflection contract");
            if (contract.import) {
                check_import(m, contract.import);
                require(!m.rva && !m.il_size, "unexpected managed QCall body");
            } else if (contract.action == Action::Pointer || contract.action == Action::AsObject ||
                       contract.action == Action::AsBytes || contract.action == Action::TableOf) {
                require(intrinsics.count(m.token) && m.il_size, "missing comparer intrinsic");
            } else if (contract.action == Action::Primitive) {
                require(!m.il_size && !m.rva && !m.local_signature, "invalid primitive type internal call");
            } else if (contract.action == Action::Managed) {
                require(contract.locals.empty() ? !m.local_signature && !m.local_count :
                        m.local_signature >> 24 == 17 && m.local_count == contract.locals.at(1) &&
                        matches(t.blob(t.get(17, m.local_signature & mask, 0)), contract.locals),
                        "invalid comparer reflection locals");
            }
            const auto& sig = contract.signature;
            auto& body = program.add(m, sig.at(sig[0] & 0x10 ? 3 : 2) != 1, contract.action);
            if (contract.action == Action::Virtual) {
                const auto& method = unique(program.runtime, m.name,
                    [&](metadata::FileRange range) { return matches(range, sig); });
                require((method.flags & 0x140) == 0x40 && !method.impl_flags && method.il_size,
                        "invalid RuntimeType override");
                body.dispatch = method.token;
            }
            if (contract.action == Action::CastCache) {
                // Reuse the verifier and interpreter backing RuntimeType.IsInstanceOfType.
                Linker linker{{core, types, intrinsics}, program.casts};
                linker.check_layout(CastEntry, {"_version", "_source", "_targetAndResult"});
                linker.check_layout(VolatileUInt, {"Value"});
                linker.check_layout(VolatileWord, {"Value"});
                program.probe = &linker.bind(m.token);
                Interpreter verifier;
                for (const auto& item : program.casts)
                    if (item.first->service == Service::Managed) verifier.run<true>(item.second, {}, 1);
                program.bytes += linker.total;
            }
        }
        for (const auto& item : program.methods) {
            const auto& m = item.second;
            if (m.dispatch) require(program.methods.count(m.dispatch), "missing RuntimeType implementation");
        }
    }
    struct Field {
        const char* owner;
        const char* name;
        uint32_t flags;
        Pattern sig;
        Member member;
    };
    void bind_fields(const std::vector<Field>& fields) {
        const auto& t = core.tables;
        for (const auto& field : fields) {
            const auto row = type(field.owner) & mask;
            const auto end = row < t.count(2) ? t.get(2, row + 1, 4) : t.count(4) + 1;
            bool found = false;
            for (auto i = t.get(2, row, 4); i < end; ++i) {
                if (t.string(t.get(4, i, 1)) != field.name) continue;
                require(!found && t.get(4, i, 0) == field.flags && matches(t.blob(t.get(4, i, 2)), field.sig),
                        "invalid reflection storage");
                // The backing field verifies the primitive layout only. Do
                // not authorize it as the RawData.Data field of a box.
                if (field.member != Member::Backing) program.fields.emplace(0x04000000u | i, field.member);
                found = true;
            }
            require(found, "missing reflection storage");
        }
    }
    void reflection() {
        bind_methods(dependencies());
        static const std::vector<Field> supported{
            {type_handle, "m_type", 3, {6,0x12,RuntimeClass}, Member::Runtime},
            {runtime_type, "m_handle", 3, {6,0x18}, Member::Native},
            {native_type, "m_asTAddr", 0x21, {6,0xf,1}, Member::Address},
            {qtype, "_ptr", 1, {6,0xf,1}, Member::TypeAddress},
            {qtype, "_handle", 1, {6,0x18}, Member::Handle},
            {handle, "_ptr", 1, {6,0xf,1}, Member::Pointer},
            {table_type, "Flags", 1, {6,9}, Member::Flags},
            {helpers, "s_table", 0x13, {6,0x1d,8}, Member::Table},
        };
        check_layout(QCallType, {"_ptr", "_handle"});
        check_layout(HandleType, {"m_type"});
        check_layout(NativeType, {"m_asTAddr"});
        bind_fields(supported);
    }

#include "vm/typed/linked_enum_comparer_bind.inc"
#include "vm/typed/linked_nullable_order_bind.inc"

    void factory(const TimeComparerRequest& site) {
        const auto& t = core.tables;
        const auto& target = program.target;
        program.primitive = site.integer_tag() ? site.integer_tag() : site.floating_tag();
        const auto row = target.owner & mask;
        const auto& get = *target.declaration;
        require(!get.local_signature && !get.local_count && !get.parameter_count, "invalid comparer getter");
        program.getter = &program.add(get, true);
        program.initializer = &program.add(special(target.owner, true, 0x1891), false);
        program.constructor = &program.add(special(target.implementation, false, 0x1886), false);
        const auto& base_ctor = special(target.owner, false, 0x1884);
        program.add(base_ctor, false);
        const auto& code = program.getter->fn.code;
        require(code.size() == 2 && code.front().op == 0x7e && code.back().op == 0x2a,
                "invalid comparer getter IL");
        const auto open = [&](Shape& s) {
            uint32_t value = 0;
            return s.take({0x15, 0x12}) && s.type_def(value) && value == target.owner && s.end({1,0x13,0});
        };
        const auto field = t.get(2, row, 4);
        Shape field_sig(core, t.blob(t.get(4, field, 2)));
        require(t.get(2, row + 1, 4) == field + 1 && t.get(4, field, 0) == 0x31 &&
                t.string(t.get(4, field, 1)) == "<Default>k__BackingField" && field_sig.take({6}) &&
                open(field_sig), "invalid comparer backing field");
        program.field = code.front().operand;
        const auto field_row = program.field & mask;
        require(program.field >> 24 == 10 && field_row && field_row <= t.count(10),
                "invalid comparer field MemberRef");
        const auto parent = t.get(10, field_row, 0);
        Shape ref_sig(core, t.blob(t.get(10, field_row, 2)));
        require((parent & 7) == 4 && (parent >> 3) && (parent >> 3) <= t.count(27) &&
                t.string(t.get(10, field_row, 1)) == t.string(t.get(4, field, 1)) &&
                ref_sig.take({6}) && open(ref_sig), "invalid comparer field binding");
        Shape owner(core, t.blob(t.get(27, parent >> 3, 0)));
        require(open(owner), "invalid generic backing field owner");
        program.base_spec = 0x1b000000u | (parent >> 3);
        const auto& ctor = program.constructor->fn.code;
        require(ctor.size() == 3 && ctor[0].op == 2 && ctor[1].op == 0x28 && ctor[2].op == 0x2a &&
                ctor[1].operand >> 24 == 10, "invalid comparer constructor");
        const auto reference = ctor[1].operand & mask;
        const auto base = program.nullable ? t.get(2, target.implementation & mask, 3) * 2 : parent;
        require(reference && reference <= t.count(10) && t.get(10, reference, 0) == base &&
                t.string(t.get(10, reference, 1)) == ".ctor" &&
                Shape(core, t.blob(t.get(10, reference, 2))).end({0x20,0,1}), "invalid comparer base call");
        program.aliases.emplace(ctor[1].operand, base_ctor.token);
        const auto helper = type("System.Collections.Generic.ComparerHelpers");
        const auto name = site.equality() ? "CreateDefaultEqualityComparer" : "CreateDefaultComparer";
        const auto& m = unique(helper, name,
            [&](metadata::FileRange sig) { return matches(sig, {0,1,0x1c,0x12,TypeClass}); });
        require(m.flags == 0x93 && !m.impl_flags && m.local_signature >> 24 == 17 &&
                matches(t.blob(t.get(17, m.local_signature & mask, 0)),
                        {7,3,0x1c,0x12,RuntimeClass,0x12,RuntimeClass}), "invalid comparer helper");
        program.add(m, true);
        if (program.nullable) {
            nullable_queries();
            return;
        }
        if (target.enum_tag) {
            enum_factory();
            return;
        }
        if (target.argument_module) {
            // The TypeSpec comes from the local InterfaceImpl. Keep equal RIDs
            // in the argument image and in CoreLib distinct inside this run.
            require(target.interface_spec >> 24 == 27, "missing local comparer interface");
            program.closed_face = target.interface_spec | 0x80000000u;
            return;
        }
        for (uint32_t i = 1; i <= t.count(9); ++i) {
            if (t.get(9, i, 0) != (target.element & mask)) continue;
            const auto type_ref = t.get(9, i, 1);
            if ((type_ref & 3) != 2) continue;
            Shape face(core, t.blob(t.get(27, type_ref >> 2, 0)));
            uint32_t generic = 0, element = 0;
            if (face.take({0x15,0x12}) && face.type_def(generic) && generic == target.constraint &&
                (program.primitive ? face.end({1, program.primitive}) :
                    face.take({1,0x11}) && face.type_def(element) && element == target.element && face.end()))
                program.closed_face = 0x1b000000u | (type_ref >> 2);
        }
        require(program.closed_face, "missing closed comparer interface");
    }

    void sites(const TimeComparerRequest& site) {
        const auto& t = core.tables;
        for (auto id : {program.target.constraint, type("System.Void"), type("System.String")})
            program.literals.emplace(id, id);
        for (const auto& item : program.methods) {
            const auto& fn = item.second.fn;
            for (const auto& ins : fn.code) {
                const auto token = ins.operand;
                if (program.target.enum_tag && ins.op == 0xd0 && token == program.target.implementation) {
                    program.prototype = token;
                    program.literals.emplace(token, token);
                }
                if (ins.op == 0xd0 && token >> 24 == 27) {
                    Shape literal(core, t.blob(t.get(27, token & mask, 0)));
                    uint32_t definition = 0;
                    if (literal.end({0x13,0}) && fn.method == program.initializer->fn.method)
                        program.literals.emplace(token, program.element_handle());
                    else if (literal.take({0x15,0x12}) && literal.type_def(definition) &&
                             definition == program.target.implementation &&
                             literal.end({1,static_cast<uint8_t>(site.equality() ? 0x0e : 8)})) {
                        program.literals.emplace(token, token);
                        program.prototype = token;
                    }
                }
                if (ins.op != 0x28 || token >> 24 != 43) continue;
                const auto row = token & mask;
                const auto ref = t.get(43, row, 0);
                const auto target = 0x06000000u | (ref >> 1);
                const auto found = program.methods.find(target);
                if ((ref & 1) || found == program.methods.end()) continue;
                const auto& callee = *found->second.fn.method;
                const auto blob = t.blob(t.get(43, row, 1));
                const auto& owner = fn.method->type;
                const bool pointer = callee.type == unsafe_type && callee.name == "AsPointer";
                if (program.target.enum_tag && owner == runtime_type && callee.type == native_type &&
                    callee.name == "TypeHandleOf" && fn.method->name == "get_IsEnum") {
                    Shape closed(core, blob);
                    uint32_t parent = 0;
                    require(closed.take({10,1,0x12}) && closed.type_def(parent) &&
                            parent == program.target.enum_base && closed.end(), "invalid enum parent handle");
                } else if (pointer && owner == qtype)
                    require(matches(blob, {10,1,0x12,RuntimeClass}) || matches(blob, {10,1,0x11,HandleType}),
                            "invalid type handle borrow");
                else if (pointer && owner == handle)
                    require(matches(blob, {10,1,0x1e,0}), "invalid out handle borrow");
                else if (callee.type == handle && callee.name == "Create" && owner == type_handle) {
                    const auto& name = fn.method->name;
                    require((name == "GetInstantiationInternal" && matches(blob, {10,1,0x1d,0x12,RuntimeClass})) ||
                            (name == "Instantiate" && matches(blob, {10,1,0x12,RuntimeClass})) ||
                            (name == "CreateInstanceForAnotherGenericParameter" && matches(blob, {10,1,0x1c})),
                            "invalid object handle argument");
                } else continue;
                program.aliases.emplace(token, target);
            }
        }
        require(program.prototype, "missing comparer type template");
    }

#include "vm/typed/linked_comparison_factory.inc"

    void bind(const TimeComparerRequest& site) {
        index();
        if (site.factory()) {
            comparison_factory();
            return;
        }
        program.runtime = type(runtime_type);
        program.type = type(type_class);
        require(core.classes.at(program.runtime).base == type("System.Reflection.TypeInfo") &&
                core.classes.at(type("System.Reflection.TypeInfo")).base == program.type,
                "invalid RuntimeType base");
        if (site.nullable_tag()) {
            program.nullable = std::make_unique<NullableOrder>();
            program.nullable->payload = type(site.integer_name(site.nullable_tag()));
            if (!site.getter()) {
                nullable_operation(site);
                return;
            }
        }
        if (site.integer_tag() && !site.getter()) {
            integer_operation(site);
            return;
        }
        if (program.target.enum_tag && !site.getter()) {
            enum_operation(site);
            return;
        }
        reflection();
        factory(site);
        sites(site);
    }
};

#include "vm/typed/linked_time_default_run.inc"

}  // namespace comparer_init
}  // namespace

struct LinkedTimeDefault::Graph : comparer_init::Program {
    Graph(const Module& core_module, const TimeComparerRequest& site, const TimeComparerTarget& selected,
          const Module* source = nullptr) : Program(core_module, site, selected) {
        comparer_init::Binder binder{{core_module, {}, {}}, *this};
        binder.bind(site);
        if (site.factory()) {
            require(source && comparison && getter && constructor, "incomplete comparison factory");
            callback = int_delegate_spec(*source, "Comparison`1");
            if (callback == Type{}) callback = {Kind::Null};
            return;
        }
        // The nullable override has checked every branch and independently
        // bound both of its closed payload graphs before publication.
        if (nullable && operation) return;
        // There are no user inputs to this initializer. Exercise the closed
        // metadata path privately before publishing any binding to the plan.
        uint64_t remaining = 16384;
        comparer_init::Run check(*this, nullptr, remaining, 64, nullptr);
        if (operation) check.apply(std::vector<uint64_t>(site.hash() ? 1u : 2u));
        else check.execute(false);
    }
};

LinkedTimeDefault::LinkedTimeDefault(const Module& core, const TimeComparerRequest& site,
                                     const TimeComparerTarget& target)
    : graph_(std::make_shared<Graph>(core, site, target)) {}
LinkedTimeDefault::LinkedTimeDefault(const Module& core, const TimeComparerRequest& site,
                                     const TimeComparerTarget& target, const Module& source)
    : graph_(std::make_shared<Graph>(core, site, target, &source)) {}
bool LinkedTimeDefault::factory() const { return graph_->comparison != nullptr; }
const Method& LinkedTimeDefault::override_method() const {
    require(factory(), "missing comparison override");
    return *graph_->comparison->fn.method;
}
uint32_t LinkedTimeDefault::create(const Plan& plan, uint32_t callback, uint64_t& budget,
                                   uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).create(callback);
}
uint32_t LinkedTimeDefault::compare(const Plan& plan, uint32_t callback, uint32_t x, uint32_t y,
                                    const InvokeComparison& invoke, uint64_t& budget, uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).compare(callback, x, y, invoke);
}
const Method& LinkedTimeDefault::getter() const {
    return *(scalar_operation() ? graph_->operation : graph_->getter)->fn.method;
}
const Image& LinkedTimeDefault::image() const { return graph_->core.image; }
const Image& LinkedTimeDefault::field_image() const {
    return graph_->target.argument_module ? graph_->target.argument_module->image : image();
}
size_t LinkedTimeDefault::bytes() const { return graph_->bytes; }
Type LinkedTimeDefault::type() const { return graph_->receiver; }
std::vector<uint64_t> LinkedTimeDefault::field_key() const {
    const auto row = graph_->target.owner & mask;
    const auto field = graph_->core.tables.get(2, row, 4);
    return {(uint64_t{2} << 32) | graph_->target.owner, graph_->element_handle(), 0x04000000u | field};
}
Call LinkedTimeDefault::call(uint32_t token) const {
    if (factory()) return {{int_order_slot, {graph_->callback}, false}, {}, token, Builtin::LinkedTimeDefault};
    if (scalar_operation()) {
        const auto tag = graph_->target.enum_tag ? graph_->target.enum_tag : graph_->primitive;
        const Type underlying = graph_->nullable ? nullable_order_argument(type()) :
                                Type{tag >= 10 ? Kind::I64 : Kind::I32};
        return {{{Kind::I32}, std::vector<Type>(getter().parameter_count, underlying), true},
                type(), token, Builtin::LinkedTimeDefault};
    }
    return {{type(), {}, false}, {}, token, Builtin::LinkedTimeDefault};
}
bool LinkedTimeDefault::scalar_operation() const { return graph_->operation != nullptr; }
uint32_t LinkedTimeDefault::apply_nullable(const Plan& plan, const OptionalValues& arguments,
                                           const Initialize& initialize, uint64_t& budget,
                                           uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).apply_nullable(arguments, initialize);
}
const Method& LinkedTimeDefault::enum_slot() const {
    require(graph_->target.enum_tag && graph_->target.value, "missing enum slot");
    return *graph_->target.value;
}
uint32_t LinkedTimeDefault::apply_scalar(const Plan& plan, const std::vector<uint64_t>& arguments,
                                       uint64_t& budget, uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).apply(arguments);
}
uint32_t LinkedTimeDefault::enum_equals(const Plan& plan, uint64_t left_bits, uint32_t other_handle,
                                        uint64_t other_bits, uint64_t& budget, uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).enum_equals(left_bits, other_handle, other_bits);
}
uint32_t LinkedTimeDefault::enum_hash(const Plan& plan, uint64_t bits,
                                      uint64_t& budget, uint32_t depth, Trace* trace) const {
    return comparer_init::Run(*graph_, &plan, budget, depth, trace).enum_hash(bits);
}
void LinkedTimeDefault::invoke(const Plan& plan, bool initialized, uint64_t& budget, uint32_t depth,
                               Trace* trace) const {
    comparer_init::Run(*graph_, &plan, budget, depth, trace).execute(initialized);
}
