// Included in LinkedValueRead::Binder. Both type arguments (!0 on the receiver
// and !!0 on the generic factories) denote the authenticated scalar family.
// A MemberRef cannot cross those scopes merely because the names match.
    struct MaterialBinder {
        using Op = MaterialOp;
        Binder& b;
        const Module& core;
        const metadata::Tables& t;
        uint32_t error, canceled, token_type, wrapper, cache, action, completion, creation;
        uint32_t type, handle, runtime, boolean, integer, large, helpers;
        metadata::TypeNode scalar{};

        uint32_t nested_wrapper() const {
            uint32_t found = 0;
            for (uint32_t i = 1; i <= t.count(41); ++i) {
                if (t.get(41, i, 1) != (b.value & mask)) continue;
                const auto row = t.get(41, i, 0);
                if (t.string(t.get(2, row, 1)) != "ValueTaskSourceAsTask") continue;
                check(!found && t.string(t.get(2, row, 2)).empty() && t.get(2, row, 0) == 0x100103);
                const auto base = t.get(2, row, 3);
                check(b.plain ? base == ((b.task & mask) << 2) :
                                (base & 3u) == 2u && b.spec(base >> 2, b.generic));
                found = 0x02000000u | row;
            }
            check(found != 0);
            return found;
        }

        explicit MaterialBinder(Binder& parent)
            : b(parent), core(b.core), t(b.t),
              error(b.definition("System", "Exception", 0x102001)),
              canceled(b.definition("System", "OperationCanceledException", 0x102001)),
              token_type(b.definition("System.Threading", "CancellationToken", 0x100109)),
              wrapper(nested_wrapper()), cache(b.definition("System.Threading.Tasks", "TaskCache", 0x100180)),
              action(b.definition("System", "Action`1", 0x101)),
              completion(b.definition("System.Threading.Tasks.Sources", "ValueTaskSourceOnCompletedFlags", 0x101)),
              creation(b.definition("System.Threading.Tasks", "TaskCreationOptions", 0x101)),
              type(b.definition("System", "Type", 0x100081)),
              handle(b.definition("System", "RuntimeTypeHandle", 0x100109)),
              runtime(b.definition("System", "RuntimeType", 0x100100)),
              boolean(b.definition("System", "Boolean", 0x102109)),
              integer(b.definition("System", "Int32", 0x102109)),
              large(b.definition("System", "UInt128", 0x100109)),
              helpers(b.definition("System.Runtime.CompilerServices", "RuntimeHelpers", 0x100181)) {
            if (b.plain) {
                check(!core.classes.at(wrapper).generic && !core.classes.at(b.source).generic);
                return;
            }
            const auto* family = async_scalar(b.plan.owner_);
            check(family && (family->element == 2 || family->element == 8 ||
                             family->element == 10 || family->element == 13));
            scalar.kind = static_cast<metadata::ElementType>(family->element);
            const auto info = b.definition("System.Reflection", "TypeInfo", 0x100081);
            check(t.get(2, runtime & mask, 3) == ((info & mask) << 2) &&
                  t.get(2, info & mask, 3) == ((type & mask) << 2));
        }

        bool task_of(Shape& sig, uint8_t arg) const {
            return sig.take({0x15, 0x12}) && named(sig, b.generic) && sig.take({1, arg}) &&
                   ((arg != 0x13 && arg != 0x1e) || sig.take({0}));
        }

        bool result_task(Shape& sig) const {
            return b.plain ? sig.take({0x12}) && named(sig, b.task) : task_of(sig, 0x13);
        }

        bool callback(Shape& sig) const {
            return sig.take({0x15, 0x12}) && named(sig, action) && sig.take({1, 0x1c});
        }

        void member_owner(uint32_t row, uint32_t owner, bool method_argument = false) const {
            check(row && row <= t.count(10));
            const auto code = t.get(10, row, 0);
            const auto spec = code >> 3;
            check((code & 7u) == 4 && spec && spec <= t.count(27));
            Shape sig(core, t.blob(t.get(27, spec, 0)));
            check((owner == b.value ? sig.take({0x15, 0x11}) : sig.take({0x15, 0x12})) &&
                  named(sig, owner) && (method_argument ? sig.end({1, 0x1e, 0}) : sig.end({1, 0x13, 0})));
        }

        const Method& constructor(uint32_t token, uint32_t owner, bool method_argument) const {
            const auto row = token & mask;
            check(token >> 24 == 10);
            member_owner(row, owner, method_argument);
            check(t.string(t.get(10, row, 1)) == ".ctor");
            const auto data = t.blob(t.get(10, row, 2));
            const auto rid = owner & mask;
            const Method* found = nullptr;
            for (auto i = t.get(2, rid, 5); i < awaiter_detail::end(core, rid, 5, 6); ++i) {
                const auto& m = awaiter_detail::at(core, 0x06000000u | i);
                if (m.name != ".ctor" || m.signature_size != data.size) continue;
                const auto* bytes = core.image.bytes.data();
                if (!std::equal(bytes + data.offset, bytes + data.offset + data.size, bytes + m.signature_offset))
                    continue;
                check(!found && core.owners.at(m.token) == owner);
                found = &m;
            }
            check(found && !found->impl_flags && found->il_size && !found->has_sections);
            metadata::validate_generic_method_constraints(core.pe, t, found->token, {scalar}, {});
            return *found;
        }

        Op slot(Op caller, const Instruction& ins) const {
            const auto token = ins.operand;
            const auto row = token & mask;
            const bool ref = token >> 24 == 10;
            check(ref || token >> 24 == 4);
            const auto name = t.string(t.get(ref ? 10 : 4, row, 1));
            const auto owner = !ref ? core.owners.at(token) : caller == Op::Source ? b.value :
                               caller == Op::Wrapper ? wrapper : b.generic;
            const auto rid = b.field(owner, name);
            const auto data = t.blob(t.get(4, rid, 2));
            if (ref) {
                member_owner(row, owner, caller == Op::FromResult);
                b.same(data, t.blob(t.get(10, row, 2)));
            } else check(rid == row);
            const auto flags = t.get(4, rid, 0);
            Shape sig(core, data);
            check(sig.take({6}));
            if (ins.is_volatile) {
                // This cache is for a canceled source that threw a non-OCE.
                // VM sources with a cancellation always carry an OCE.
                check(caller == Op::Source && owner == b.value && ref != b.plain && name == "s_canceledTask" &&
                      flags == 0x11 && (ins.op == 0x7e || ins.op == 0x80) &&
                      sig.take({0x1f}) && named(sig, b.modifier) && result_task(sig) && sig.end());
                return Op::Unreachable;
            }
            if (caller == Op::Source && owner == b.value && ref != b.plain && ins.op == 0x7b &&
                name == "_token" && flags == 0x23 && sig.end({6})) return Op::SourceToken;
            if (caller == Op::Wrapper && ref != b.plain && owner == wrapper) {
                if (ins.op == 0x7d && name == "_source" && flags == 1 &&
                    (b.plain ? sig.take({0x12}) && named(sig, b.source) && sig.end() :
                               generic_type(sig, b.source, true))) return Op::SourceField;
                if (ins.op == 0x7d && name == "_token" && flags == 0x21 && sig.end({6})) return Op::TokenField;
                check(ins.op == 0x7e && name == "s_completionAction" && flags == 0x31 && callback(sig) && sig.end());
                return Op::CompletionAction;
            }
            if (caller == Op::Ready && ref && owner == b.generic && ins.op == 0x7d &&
                name == "m_result" && flags == 3 && sig.end({0x13, 0})) return Op::ResultField;
            if (caller == Op::TypeFromHandle && owner == handle && !ref && ins.op == 0x7b &&
                name == "m_type" && flags == 3 && sig.take({0x12}) && named(sig, runtime) && sig.end())
                return Op::RuntimeType;
            if (caller == Op::Cancellation && owner == canceled && !ref && ins.op == 0x7b &&
                name == "_cancellationToken" && flags == 0x81 && sig.take({0x11}) &&
                named(sig, token_type) && sig.end()) return Op::CancelField;
            check(caller == Op::FromResult && ins.op == 0x7e && flags == 0x33);
            if (ref) {
                check(name == "s_defaultResultTask" && task_of(sig, 0x13) && sig.end());
                return Op::DefaultTask;
            }
            check(owner == cache);
            if (name == "s_int32Tasks") {
                check(sig.take({0x1d}) && task_of(sig, 8) && sig.end());
                return Op::IntTasks;
            }
            check((name == "s_trueTask" || name == "s_falseTask") && task_of(sig, 2) && sig.end());
            return name == "s_trueTask" ? Op::TrueTask : Op::FalseTask;
        }

        MaterialStep generic_call(Op caller, const Instruction& ins) const {
            const auto row = ins.operand & mask;
            check(ins.op == 0x28 && row && row <= t.count(43));
            const auto code = t.get(43, row, 0);
            check(!(code & 1u));
            const auto& m = awaiter_detail::at(core, 0x06000000u | (code >> 1));
            const auto owner = core.owners.at(m.token);
            Shape sig(core, {m.signature_offset, m.signature_size});
            Shape args(core, t.blob(t.get(43, row, 1)));
            check(m.flags == 0x96 && m.il_size && !m.has_sections);
            metadata::validate_generic_method_constraints(core.pe, t, m.token, {}, {scalar});
            if (caller == Op::FromResult) {
                check(owner == helpers && !m.impl_flags && m.name == "IsReferenceOrContainsReferences" &&
                      sig.end({0x10, 1, 0, 2}) && args.end({10, 1, 0x1e, 0}));
                return {Op::ContainsRefs, &m};
            }
            check(caller == Op::Source && owner == b.task && args.end({10, 1, 0x13, 0}) &&
                  sig.take({0x10, 1, 1}) && task_of(sig, 0x1e));
            if (m.name == "FromResult") {
                check(m.impl_flags == 0x100 && sig.end({0x1e, 0}));
                return {Op::FromResult, &m};
            }
            check(!m.impl_flags);
            if (m.name == "FromException" && sig.take({0x12}) && named(sig, error) && sig.end())
                return {Op::FromException, &m};
            check(m.name == "FromCanceled" && sig.take({0x11}) && named(sig, token_type) && sig.end());
            return {Op::Unreachable, &m};
        }

        MaterialStep member_call(Op caller, const Instruction& ins) const {
            const auto token = ins.operand;
            if (ins.op == 0x6f) {
                const auto name = t.string(t.get(10, token & mask, 1));
                const auto& m = b.method(token, b.source, name);
                Shape sig(core, {m.signature_offset, m.signature_size});
                check(m.flags == 0x5c6 && !m.impl_flags && !m.il_size);
                metadata::validate_generic_method_constraints(core.pe, t, m.token, {scalar}, {});
                if (caller == Op::Source && name == "GetStatus" && sig.take({0x20, 1, 0x11}) &&
                    named(sig, b.status) && sig.end({6})) return {Op::SourceStatus, &m};
                if (caller == Op::Source && name == "GetResult" && sig.end({0x20, 1, 0x13, 0, 6}))
                    return {Op::SourceResult, &m};
                check(caller == Op::Wrapper && name == "OnCompleted" && sig.take({0x20, 4, 1}) &&
                      callback(sig) && sig.take({0x1c, 6, 0x11}) && named(sig, completion) && sig.end());
                return {Op::Register, &m};
            }
            check(ins.op == (caller == Op::Wrapper ? 0x28u : 0x73u));
            if (caller == Op::Source) {
                const auto code = t.get(10, token & mask, 0);
                check((code & 7u) == 4 && (code >> 3) && (code >> 3) <= t.count(27));
                if (!b.spec(code >> 3, b.generic)) {
                    const auto& m = constructor(token, wrapper, false);
                    Shape sig(core, {m.signature_offset, m.signature_size});
                    check(m.flags == 0x1886 && sig.take({0x20, 2, 1, 0x15, 0x12}) &&
                          named(sig, b.source) && sig.end({1, 0x13, 0, 6}));
                    return {Op::Wrapper, &m};
                }
            }
            const auto& m = constructor(token, b.generic, caller == Op::FromResult || caller == Op::FromException);
            Shape sig(core, {m.signature_offset, m.signature_size});
            check(m.flags == 0x1883);
            if (caller == Op::FromResult && sig.end({0x20, 1, 1, 0x13, 0})) return {Op::Ready, &m};
            check((caller == Op::FromException || caller == Op::Source || caller == Op::Wrapper) &&
                  sig.end({0x20, 0, 1}));
            return {Op::Promise, &m};
        }

        MaterialStep call(Op caller, const Instruction& ins) const {
            if (b.plain) check(ins.operand >> 24 == 6);
            if (ins.operand >> 24 == 43) return generic_call(caller, ins);
            if (ins.operand >> 24 == 10) return member_call(caller, ins);
            const auto& m = awaiter_detail::at(core, ins.operand);
            const auto owner = core.owners.at(m.token);
            Shape sig(core, {m.signature_offset, m.signature_size});
            if (b.plain && owner == b.source) {
                check(ins.op == 0x6f && m.flags == 0x5c6 && !m.impl_flags && !m.il_size &&
                      b.find(b.source, m.name).token == m.token);
                if (caller == Op::Source && m.name == "GetStatus" && sig.take({0x20, 1, 0x11}) &&
                    named(sig, b.status) && sig.end({6})) return {Op::SourceStatus, &m};
                if (caller == Op::Source && m.name == "GetResult" && sig.end({0x20, 1, 1, 6}))
                    return {Op::SourceResult, &m};
                check(caller == Op::Wrapper && m.name == "OnCompleted" && sig.take({0x20, 4, 1}) &&
                      callback(sig) && sig.take({0x1c, 6, 0x11}) && named(sig, completion) && sig.end());
                return {Op::Register, &m};
            }
            check(m.il_size && !m.impl_flags && !m.has_sections);
            if (b.plain && owner == b.task && caller == Op::Source && ins.op == 0x28) {
                if (m.name == "get_CompletedTask") return {Op::Completed, &m};
                check(m.flags == 0x96 && sig.take({0, 1}) && result_task(sig));
                if (m.name == "FromException" && sig.take({0x12}) && named(sig, error) && sig.end())
                    return {Op::FromException, &m};
                check(m.name == "FromCanceled" && sig.take({0x11}) && named(sig, token_type) && sig.end());
                return {Op::Unreachable, &m};
            }
            if (b.plain && m.name == ".ctor" && m.flags == 0x1883) {
                if (owner == wrapper && caller == Op::Source && ins.op == 0x73 &&
                    sig.take({0x20, 2, 1, 0x12}) && named(sig, b.source) && sig.end({6}))
                    return {Op::Wrapper, &m};
                check(owner == b.task && sig.end({0x20, 0, 1}) &&
                      ((caller == Op::Wrapper && ins.op == 0x28) ||
                       ((caller == Op::Source || caller == Op::FromException) && ins.op == 0x73)));
                return {Op::Allocate, &m};
            }
            if (caller == Op::FromResult && owner == type && ins.op == 0x28) {
                if (m.name == "GetTypeFromHandle" && m.flags == 0x96 && sig.take({0, 1, 0x12}) &&
                    named(sig, type) && sig.take({0x11}) && named(sig, handle) && sig.end())
                    return {Op::TypeFromHandle, &m};
                check(m.name == "op_Equality" && m.flags == 0x896 && sig.take({0, 2, 2, 0x12}) &&
                      named(sig, type) && sig.take({0x12}) && named(sig, type) && sig.end());
                return {Op::TypeEqual, &m};
            }
            if (caller == Op::Source && owner == canceled && ins.op == 0x6f && m.flags == 0x886 &&
                m.name == "get_CancellationToken" && sig.take({0x20, 0, 0x11}) && named(sig, token_type) && sig.end())
                return {Op::Cancellation, &m};
            if (owner == b.task && m.flags == 0x83 && ins.op == 0x6f) {
                if (caller == Op::FromException && m.name == "TrySetException" && sig.end({0x20, 1, 2, 0x1c}))
                    return {Op::SetFault, &m};
                check(caller == Op::Source && m.name == "TrySetCanceled" && sig.take({0x20, 2, 2, 0x11}) &&
                      named(sig, token_type) && sig.end({0x1c}));
                return {Op::SetCanceled, &m};
            }
            if (owner == b.task && ins.op == 0x28 && m.name == ".ctor" && m.flags == 0x1883) {
                if (caller == Op::Promise && sig.end({0x20, 0, 1})) return {Op::Allocate, &m};
                check(caller == Op::Ready && sig.take({0x20, 3, 1, 2, 0x11}) && named(sig, creation) &&
                      sig.take({0x11}) && named(sig, token_type) && sig.end());
                return {Op::Initialize, &m};
            }
            // These targets are still authenticated. Closed scalar sizes <= 8,
            // sealed RuntimeType handles and non-null caught exceptions exclude
            // the corresponding branches. Executing one fails closed.
            if (caller == Op::TypeEqual && owner == type && m.name == "Equals" && m.flags == 0x1c6 &&
                ins.op == 0x6f && sig.take({0x20, 1, 2, 0x12}) && named(sig, type) && sig.end())
                return {Op::Unreachable, &m};
            if (caller == Op::FromResult && owner == large && m.name == "op_Equality" && m.flags == 0x896 &&
                ins.op == 0x28 && sig.take({0, 2, 2, 0x11}) && named(sig, large) && sig.take({0x11}) &&
                named(sig, large) && sig.end()) return {Op::Unreachable, &m};
            if (caller == Op::Source && owner == token_type && m.name == ".ctor" && m.flags == 0x1886 &&
                ins.op == 0x73 && sig.end({0x20, 1, 1, 2})) return {Op::Unreachable, &m};
            check(caller == Op::FromException && owner == b.definition("System", "ThrowHelper", 0x100180) &&
                  ins.op == 0x28 && m.name == "ThrowArgumentNullException" && m.flags == 0x93 &&
                  sig.take({0, 1, 1, 0x11}) && named(sig, b.definition("System", "ExceptionArgument", 0x100)) &&
                  sig.end());
            return {Op::Unreachable, &m};
        }

#include "vm/typed/linked_value_material_verify.inc"
    };
