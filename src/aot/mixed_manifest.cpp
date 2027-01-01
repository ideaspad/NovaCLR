#include "mixed_manifest.h"

#include "managed_ir.h"
#include "bcl/net10/readonly_bytes.h"
#include "bcl/net10/service_catalog.h"
#include "loader/framework_input.h"
#include "prepare/call_plan.h"
#include "types/assignability.h"

#include <initializer_list>
#include <map>
#include <set>
#include <tuple>

namespace novaclr::aot {

MixedProof describe_mixed(const prepare::CallPlan& plan, const types::InstantiationTable& types,
                          std::uint32_t profile) {
    using Word = std::uint32_t;
    if (plan.host_entry || plan.callback.image || plan.callback.token) {
        throw Failure{Error::Unsupported, "Host entry plans require ordinary seal"};
    }
    if (plan.lifetime_enabled || plan.tracing_enabled || plan.resources_enabled ||
        plan.platform_sync_enabled || plan.resource_key_experiment ||
        plan.com_absent_experiment) {
        throw Failure{Error::Unsupported, "Lifetime plans require ordinary seal"};
    }
    if ((profile != win_x64 && profile != wasm32) ||
        (profile == wasm32 && (plan.instances || types.scope().core_library()))) {
        throw Failure{Error::Unsupported, "Unsupported mixed plan target or profile"};
    }
    if (plan.instances && plan.instances != &types) {
        throw Failure{Error::WrongState, "mixed plan belongs to another type scope"};
    }
    const bool managed_scope = types.scope().core_library().has_value();
    const auto reject_finalizable = [&](Word type, Word il = unknown_offset,
                                        Word token = 0, Word image = 0) {
        if (managed_scope && type && types::has_finalizer_override(types, type)) {
            throw Failure{Error::Unsupported, "Lifetime plans require ordinary seal",
                          unknown_offset, il, token, 0, image};
        }
    };
    const auto reject_finalizer = [&](Word method, Word il = unknown_offset,
                                      Word token = 0, Word image = 0) {
        if (managed_scope && method && types::is_finalizer_method(types, method)) {
            throw Failure{Error::Unsupported, "Lifetime plans require ordinary seal",
                          unknown_offset, il, token, 0, image};
        }
    };
    MixedProof proof;
    std::vector<Word> activations;
    std::vector<Word> borrow_proof;
    std::vector<Word> function_proof;
    std::map<Word, std::map<Word, const ir::ManagedSite*>> sites_by_method;
    std::set<Word> instance_fields;
    std::size_t borrowed_callers = 0;
    auto& words = proof.words;
    std::set<Word> seen;
    std::vector<Word> pending;
    const auto put = [&](std::initializer_list<Word> values) {
        words.insert(words.end(), values);
    };
    const auto put_borrow = [&](std::initializer_list<Word> values) {
        borrow_proof.insert(borrow_proof.end(), values);
    };
    const auto count = [](const auto& values) {
        if (values.size() > UINT32_MAX) {
            throw Failure{Error::LimitExceeded, "oversized mixed plan"};
        }
        return static_cast<Word>(values.size());
    };
    const auto include = [&](Word type) {
        if (type && seen.insert(type).second) {
            pending.push_back(type);
        }
    };
    const auto arguments = [&](const auto& values) {
        put({count(values)});
        for (const auto value : values) {
            put({value});
            include(value);
        }
    };
    const auto include_method = [&](Word target) {
        if (!target) {
            return;
        }
        const auto& method = types.method(target);
        put({target, method.owner, method.definition.image, method.definition.token, method.result,
             method.read_only_index, method.vararg});
        include(method.owner);
        include(method.result);
        arguments(method.arguments);
        arguments(method.parameters);
    };
    const auto include_function_method = [&](Word target) {
        if (!target) {
            return;
        }
        const auto& method = types.method(target);
        function_proof.insert(function_proof.end(),
                              {target, method.owner, method.definition.image, method.definition.token,
                               method.result, method.read_only_index, method.vararg});
        include(method.owner);
        include(method.result);
        function_proof.push_back(count(method.arguments));
        for (const auto value : method.arguments) {
            function_proof.push_back(value);
            include(value);
        }
        function_proof.push_back(count(method.parameters));
        for (const auto value : method.parameters) {
            function_proof.push_back(value);
            include(value);
        }
    };
    bool legacy_method_fnptr = false;
    const auto include_value = [&](ir::ValueType value) {
        // First-class 0x1b function pointers carry an interned signature TypeId;
        // delegate-only loads carry 0 (their MethodId is bound at the site symbol).
        // Legacy singleton calli sites retain MethodId compatibility until removed.
        if (value.kind == ir::Kind::Function) {
            if (!value.type) {
                return;
            }
            if (legacy_method_fnptr) {
                include_method(value.type);
                return;
            }
            if (types.type(value.type).element != 0x1bu) {
                throw Failure{Error::BadImage, "Invalid managed function pointer type"};
            }
            include(value.type);
        } else {
            include(value.type);
        }
    };
    const auto include_fact = [&](const ir::Fact& value) {
        include(value.element_type);
        include(value.object_type);
        if (value.kind == ir::FactKind::Type || value.kind == ir::FactKind::TypeToken ||
            value.kind == ir::FactKind::TypedReferent) {
            include(value.bits);
        }
    };

    // Include all checked methods, including interpreted dependencies and
    // implicit initialization. The emitted y operands use these exact IDs.
    put({plan.entry, count(plan.methods)});
    for (const auto& row : plan.methods) {
        const auto& method = types.method(row.id);
        if (method.owner != row.owner || method.definition != row.definition) {
            throw Failure{Error::BadImage, "Mixed method binding changed"};
        }
        reject_finalizer(row.id, unknown_offset, row.definition.token, row.definition.image);
        const auto [method_it, inserted] = sites_by_method.emplace(row.id, std::map<Word, const ir::ManagedSite*>{});
        if (!inserted) {
            throw Failure{Error::BadImage, "Duplicate mixed method id"};
        }
        const auto calls_it = plan.borrow_calls.find(row.id);
        const auto expected_borrows = calls_it == plan.borrow_calls.end() ? std::size_t{0} : calls_it->second.size();
        if (row.borrowed_calls != expected_borrows) {
            throw Failure{Error::BadImage, "Mixed borrow call count mismatch"};
        }
        if (row.borrowed_calls) {
            ++borrowed_callers;
        }
        // A factory can authorize several closed substitutions at the
        // same caller. A service ordinal or a list of constructor bodies
        // alone does not witness which argument selects which constructor.
        if (const auto* factory = plan.dispatch.factory(row.id)) {
            const auto& [caller, definition, prototype, reverse, sort_helper, targets] = *factory;
            include(definition);
            include(prototype);
            const Word mode = static_cast<Word>(reverse) | (sort_helper ? 2u : 0u);
            activations.insert(activations.end(), {caller, definition, prototype, mode, count(targets)});
            for (const auto& [argument, interface_type, constructor] : targets) {
                if (constructor) {
                    reject_finalizable(types.method(constructor).owner, unknown_offset,
                                       row.definition.token, row.definition.image);
                    reject_finalizer(constructor, unknown_offset,
                                     row.definition.token, row.definition.image);
                }
                include(argument);
                include(interface_type);
                activations.insert(activations.end(), {argument, interface_type, constructor});
            }
        }
        const auto& body = row.checked;
        if (managed_scope) {
            bcl::net10::validate_restricted_method(types, row.id, row.definition, body);
        }
        legacy_method_fnptr = false;
        for (const auto& site : body.sites) {
            if ((site.op == ir::ManagedOp::LoadFunction && site.binding.value.kind != ir::Kind::Function &&
                 site.result.type != 0) ||
                (site.op == ir::ManagedOp::CallIndirect && site.binding.owner.kind != ir::Kind::Function)) {
                legacy_method_fnptr = true;
                break;
            }
        }
        include(row.owner);
        include(method.result);
        put({row.id, row.owner, row.definition.image, row.definition.token, method.result,
             method.read_only_index, method.vararg});
        arguments(method.arguments);
        arguments(method.parameters);
        const auto description = describe_managed_ir(body);
        put({count(description)});
        words.insert(words.end(), description.begin(), description.end());
        for (const auto& local : body.locals) {
            include_value(local);
        }
        for (const auto& proof_row : body.proofs) {
            include_fact(proof_row.left);
            include_fact(proof_row.right);
        }
        for (const auto& site : body.sites) {
            if (site.binding.service & 0x80000000u) {
                throw Failure{Error::Unsupported, "Lifetime plans require ordinary seal",
                              unknown_offset, site.il_offset, row.definition.token, 0,
                              row.definition.image};
            }
            if (managed_scope && site.binding.service) {
                bcl::net10::validate_restricted_site(types, row.id, site, &body);
            }
            {
                using M = ir::ManagedOp;
                if (site.op == M::NewObject) {
                    if (site.binding.owner.kind == ir::Kind::Ref) {
                        reject_finalizable(site.binding.owner.type, site.il_offset,
                                           row.definition.token, row.definition.image);
                    }
                    if (site.result.kind == ir::Kind::Ref) {
                        reject_finalizable(site.result.type, site.il_offset,
                                           row.definition.token, row.definition.image);
                    }
                }
                if (!site.binding.service &&
                    (site.op == M::Call || site.op == M::CallVirt ||
                     site.op == M::LoadFunction || site.op == M::LoadVirtualFunction)) {
                    reject_finalizer(site.binding.symbol, site.il_offset,
                                     row.definition.token, row.definition.image);
                }
                if (site.binding.function) {
                    reject_finalizer(site.binding.function, site.il_offset,
                                     row.definition.token, row.definition.image);
                }
                if ((site.op == M::LoadField || site.op == M::StoreField || site.op == M::FieldAddress) &&
                    site.binding.owner.kind == ir::Kind::Ref) {
                    reject_finalizable(site.binding.owner.type, site.il_offset,
                                       row.definition.token, row.definition.image);
                }
                if (!site.binding.service &&
                    (site.op == M::CastClass || site.op == M::IsInstance)) {
                    reject_finalizable(site.binding.symbol, site.il_offset,
                                       row.definition.token, row.definition.image);
                }
            }
            method_it->second.emplace(site.il_offset, &site);
            if (site.binding.symbol) {
                using M = ir::ManagedOp;
                if (site.op == M::LoadField || site.op == M::StoreField || site.op == M::FieldAddress) {
                    instance_fields.insert(site.binding.symbol);
                } else if (!site.binding.service &&
                           (site.op == M::Box || site.op == M::Unbox || site.op == M::UnboxAny ||
                            site.op == M::IsInstance || site.op == M::CastClass || site.op == M::SizeOf ||
                            site.op == M::InitObject || site.op == M::CopyObject || site.op == M::NewArray ||
                            site.op == M::TypeToken || site.op == M::MkRefAny || site.op == M::RefAnyVal)) {
                    include(site.binding.symbol);
                }
            }
            include_value(site.binding.owner);
            include_value(site.binding.value);
            include(site.binding.constrained_type);
            include(site.binding.receiver_type);
            if (!site.binding.service && site.op == ir::ManagedOp::LoadVirtualFunction) {
                include_method(site.binding.symbol);
            } else if (!site.binding.service && site.op == ir::ManagedOp::LoadFunction) {
                if (site.binding.value.kind == ir::Kind::Function) {
                    include_value(site.result);
                    include_method(site.binding.symbol);
                } else {
                    include_method(site.result.type ? site.result.type : site.binding.symbol);
                }
            } else {
                include_value(site.result);
            }
            for (const auto& input : site.input_facts) {
                include_fact(input);
            }
            for (const auto& parameter : site.binding.parameters) {
                include_value(parameter);
            }
            for (const auto& root : site.roots) {
                if (root.value.kind == ir::Kind::Ref) {
                    reject_finalizable(root.value.type, site.il_offset,
                                       row.definition.token, row.definition.image);
                }
                include_value(root.value);
            }
        }
        for (const auto& region : body.regions) {
            if (!region.flags) {
                include(region.type_or_filter);
            }
        }
    }
    if (borrowed_callers != plan.borrow_calls.size()) {
        throw Failure{Error::BadImage, "Mixed borrow call caller missing"};
    }
    put({count(plan.fields)});
    for (const auto& row : plan.fields) {
        const auto& field = types.field(row.id);
        if (field.owner != row.owner) {
            throw Failure{Error::BadImage, "Mixed field owner changed"};
        }
        reject_finalizable(field.value, unknown_offset, field.definition.token, field.definition.image);
        include(field.value);
        put({row.id, row.owner, field.definition.image, field.definition.token, field.value,
             row.reference, row.immutable_null, row.thread_static});
    }
    put({count(plan.types)});
    for (const auto& row : plan.types) {
        include(row.id);
        put({row.id, row.module, row.initializer, row.before_field_init, row.explicit_run});
    }
    put({count(plan.missing_bases)});
    for (const auto& base : plan.missing_bases) {
        put({base.image, base.type_ref});
    }
    put({count(plan.dispatch.targets())});
    for (const auto& [key, target] : plan.dispatch.targets()) {
        const auto [caller, offset, declaration, receiver] = key;
        reject_finalizable(receiver, offset);
        reject_finalizer(declaration, offset);
        reject_finalizer(target.method, offset);
        include(receiver);
        put({caller, offset, declaration, receiver, target.method,
             static_cast<Word>(target.receiver), target.explicit_implementation});
    }

    put({count(plan.dispatch.invoked_delegates())});
    for (const auto owner : plan.dispatch.invoked_delegates()) {
        include(owner);
        put({owner});
    }
    put({count(plan.dispatch.delegate_targets())});
    for (const auto& [owner, targets] : plan.dispatch.delegate_targets()) {
        include(owner);
        put({owner, count(targets)});
        for (const auto target : targets) {
            reject_finalizer(target);
            include_method(target);
        }
    }
    if (!plan.dispatch.function_targets().empty() || !plan.dispatch.invoked_functions().empty()) {
        function_proof.push_back(count(plan.dispatch.invoked_functions()));
        for (const auto sig : plan.dispatch.invoked_functions()) {
            if (types.type(sig).element != 0x1bu) {
                throw Failure{Error::BadImage, "Invalid invoked function signature"};
            }
            include(sig);
            function_proof.push_back(sig);
        }
        function_proof.push_back(count(plan.dispatch.function_targets()));
        for (const auto& [sig, targets] : plan.dispatch.function_targets()) {
            if (types.type(sig).element != 0x1bu) {
                throw Failure{Error::BadImage, "Invalid function target signature"};
            }
            include(sig);
            function_proof.push_back(sig);
            function_proof.push_back(count(targets));
            for (const auto target : targets) {
                if (!target) {
                    throw Failure{Error::BadImage, "Invalid function target"};
                }
                reject_finalizer(target);
                include_function_method(target);
            }
        }
    }
    put({count(plan.type_tokens)});
    for (const auto& [site, token] : plan.type_tokens) {
        put({site.first, site.second, token.represented, token.handle});
        include(token.represented);
        include(token.handle);
    }

    if (managed_scope) {
        std::vector<bcl::net10::readonly_bytes::CheckedEntry> ro_methods;
        ro_methods.reserve(plan.methods.size());
        for (const auto& row : plan.methods) {
            ro_methods.push_back({row.id, &row.checked});
        }
        std::uint32_t remaining = 1u << 24;
        bcl::net10::readonly_bytes::verify_plan(
            types, ro_methods,
            [&](std::uint32_t caller, std::uint32_t il_offset,
                std::uint32_t slot, std::uint32_t receiver, std::uint32_t) -> std::uint32_t {
                const auto d = plan.dispatch.select(caller, il_offset, slot, receiver);
                return d.receiver == types::ReceiverAction::BorrowValue ? d.method : 0u;
            },
            &remaining);
    }

    // Bind instance field declarations, value-type field references, and
    // direct borrow-returning call proofs before sealing the type graph.
    if (!instance_fields.empty() || !plan.field_references.empty() || !plan.borrow_calls.empty()) {
        put_borrow({count(instance_fields)});
        for (const auto field_id : instance_fields) {
            const auto& field = types.field(field_id);
            reject_finalizable(field.owner, unknown_offset, field.definition.token, field.definition.image);
            include(field.owner);
            include(field.value);
            put_borrow({field_id, field.owner, field.definition.image, field.definition.token,
                        field.value, field.flags, 0u});
        }
        put_borrow({count(plan.field_references)});
        for (const auto& [location, reference] : plan.field_references) {
            const auto [caller, offset] = location;
            const auto caller_it = sites_by_method.find(caller);
            if (caller_it == sites_by_method.end()) {
                throw Failure{Error::BadImage, "Mixed field reference caller missing", unknown_offset, offset};
            }
            const auto field_id = reference.id();
            const auto& field = types.field(field_id);
            reject_finalizable(field.owner, offset, field.definition.token, field.definition.image);
            include(field.owner);
            include(field.value);
            bool is_address = false;
            const ir::ManagedSite* matched = nullptr;
            const auto site_it = caller_it->second.find(offset);
            if (site_it != caller_it->second.end()) {
                const auto& site = *site_it->second;
                using M = ir::ManagedOp;
                if (!site.binding.service &&
                    (site.op == M::LoadField || site.op == M::StoreField || site.op == M::FieldAddress)) {
                    if (site.binding.symbol != field_id) {
                        throw Failure{Error::BadImage, "Mixed field reference binding mismatch",
                                      unknown_offset, offset};
                    }
                    if (site.op == M::FieldAddress && site.binding.owner.kind == ir::Kind::Value) {
                        if (!reference.matches_address(site)) {
                            throw Failure{Error::BadImage, "Mixed field address proof mismatch",
                                          unknown_offset, offset};
                        }
                        is_address = true;
                        matched = &site;
                    }
                }
            }
            put_borrow({caller, offset, field_id, field.owner, field.definition.image,
                        field.definition.token, field.value, field.flags,
                        static_cast<Word>(reference.enum_kind()), is_address});
            if (is_address) {
                put_borrow({static_cast<Word>(matched->binding.value.kind),
                            static_cast<Word>(matched->result.kind),
                            matched->result.type, matched->result.readonly_byref});
            }
        }
        put_borrow({count(plan.borrow_calls)});
        for (const auto& [caller, calls] : plan.borrow_calls) {
            const auto caller_it = sites_by_method.find(caller);
            if (caller_it == sites_by_method.end()) {
                throw Failure{Error::BadImage, "Mixed borrow caller missing"};
            }
            put_borrow({caller, count(calls)});
            for (const auto& [offset, call] : calls) {
                const auto site_it = caller_it->second.find(offset);
                const auto& binding = call.binding();
                const bool borrow_result = binding.value.type != 0 &&
                    (binding.value.kind == ir::Kind::ByRef ||
                     (binding.value.kind == ir::Kind::Value && !binding.value.readonly_byref));
                if (site_it == caller_it->second.end() ||
                    site_it->second->op !=
                        (binding.constructor ? ir::ManagedOp::NewObject : ir::ManagedOp::Call) ||
                    site_it->second->binding.service ||
                    !(site_it->second->binding == binding) ||
                    !(site_it->second->result == binding.value) ||
                    !borrow_result ||
                    !sites_by_method.count(binding.symbol)) {
                    throw Failure{Error::BadImage, "Mixed borrow call proof mismatch",
                                  unknown_offset, offset};
                }
                const auto& target = types.method(binding.symbol);
                reject_finalizer(binding.symbol, offset, target.definition.token, target.definition.image);
                reject_finalizable(binding.owner.type, offset, target.definition.token, target.definition.image);
                include(target.owner);
                include(target.result);
                include(binding.owner.type);
                include(binding.value.type);
                put_borrow({offset, binding.symbol, target.owner, target.definition.image,
                            target.definition.token, target.result, target.read_only_index,
                            static_cast<Word>(binding.owner.kind), binding.owner.type,
                            binding.owner.readonly_byref, binding.readonly_receiver,
                            static_cast<Word>(binding.value.kind), binding.value.type,
                            binding.value.readonly_byref, count(binding.parameters)});
                for (const auto& parameter : binding.parameters) {
                    include(parameter.type);
                    put_borrow({static_cast<Word>(parameter.kind), parameter.type,
                                parameter.readonly_byref});
                }
            }
        }
    }

    // Serialize the closed type graph once, rather than recursively expanding
    // generic arguments. The raw image bytes also cover headers and signatures.
    const auto type_count = words.size();
    put({0});
    for (std::size_t i = 0; i < pending.size(); ++i) {
        const auto id = pending[i];
        const auto& type = types.type(id);
        put({id, type.definition.image, type.definition.token, type.element, type.open_definition});
        arguments(type.arguments);
    }
    words[type_count] = count(pending);
    // Bind the entire sealed directory, including facades. A framework
    // grant already authenticates the original bytes; never embed its DLL.
    const auto& scope = types.scope();
    put({static_cast<Word>(scope.image_count())});
    for (Word image = 0; image < scope.image_count(); ++image) {
        put({image});
        const auto& source = scope.image(image);
        if (profile == wasm32) {
            source.check_target_wasm32();
        } else {
            source.check_target_x64();
        }
        if (const auto* grant = scope.framework_input(image)) {
            const auto digest = grant->digest();
            put({1, static_cast<Word>(grant->role()), count(digest)});
            for (const char byte : digest) {
                put({static_cast<unsigned char>(byte)});
            }
        } else {
            put({0});
            proof.images.push_back(source.file());
        }
    }
    // The original Windows protocol has no trailer. A relabeled Windows
    // package must not match even for identical AnyCPU inputs and IR.
    if (profile == wasm32) {
        put({wasm32, 32u, 64u});  // target, pointer bits, VM slot bits
    }
    // No extension means no field/borrow proof grant. Older proofs cannot
    // bind a plan that relies on instance fields, value-type field
    // references, or direct borrow-returning call summaries.
    if (!borrow_proof.empty()) {
        put({0x4e434231u, count(borrow_proof)});
        words.insert(words.end(), borrow_proof.begin(), borrow_proof.end());
    }
    // No extension means no activation grant. Older proofs cannot bind
    // a plan that now needs any of these closed substitutions.
    if (!activations.empty()) {
        put({0x4e434131u, count(activations)});
        words.insert(words.end(), activations.begin(), activations.end());
    }
    // No extension means no closed 0x1b function-target grant ("NCP1").
    if (!function_proof.empty()) {
        put({0x4e435031u, count(function_proof)});
        words.insert(words.end(), function_proof.begin(), function_proof.end());
    }
    return proof;
}

}  // namespace novaclr::aot
