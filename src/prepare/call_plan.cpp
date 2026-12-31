#include "prepare/call_plan.h"

#include "il/verify.h"
#include "plan_graph.h"

#include <utility>

namespace novaclr::prepare {

bool ordinary_transfer_method(const types::InstantiationTable& table,
                              const types::MethodInstance& method) {
    const auto def = method.definition;
    const auto info = table.scope().image(def.image).method(def.token);
    // Static managed IL with the default calling convention. Synchronized,
    // generic and special activations need other continuation contracts.
    if (!(method.flags & 0x10u) || (method.flags & 0x2440u) || !info.rva ||
        (info.impl_flags & 0x1027u) || !info.signature.size || info.signature.data[0] != 0 ||
        info.name == ".ctor" || info.name == ".cctor" || !method.arguments.empty() ||
        !table.type(method.owner).arguments.empty()) {
        return false;
    }
    const auto result = table.type(method.result).element;
    if (result != 0x08 && result != 0x01) {
        return false;
    }
    for (const auto parameter : method.parameters) {
        if (table.type(parameter).element != 0x08) {
            return false;
        }
    }
    return true;
}

namespace {
using namespace detail;

class Planner : public PlanGraph {
public:
    using PlanGraph::PlanGraph;
    CallPlan plan(MethodId entry) {
        build(entry, [this](const types::MethodInstance& method) {
            return verify(method);
        });
        return std::move(plan_);
    }

private:
    void require_word(TypeId id) const {
        const auto kind = table_.type(id).element;
        if (kind != 0x08 && kind != 0x09) {
            reject(Error::Unsupported, "Static plan requires a 32-bit integer");
        }
    }

    il::Binding signature(MethodId id) const {
        const auto& method = table_.method(id);
        if (!(method.flags & 0x10) || (method.flags & 0x2440)) {
            reject(Error::Unsupported, "Expected a concrete static method");
        }
        for (const auto parameter : method.parameters) {
            require_word(parameter);
        }
        const bool returns = table_.type(method.result).element != 1;
        if (returns) {
            require_word(method.result);
        }
        return {id, static_cast<Index>(method.parameters.size()), returns};
    }

    ir::CheckedMethod verify(const types::MethodInstance& method) {
        const auto shape = signature(current_);
        const auto& image = scope_.image(method.definition.image);
        const auto info = image.method(method.definition.token);
        // Not IL, unmanaged, synchronized, or internal call.
        if ((info.impl_flags & 0x1027u) || !info.rva) {
            reject(Error::Unsupported, "Expected an ordinary managed IL body");
        }
        const auto body = image.body(info.token);
        if (body.has_eh) {
            reject(Error::Unsupported, "Static plan requires an EH-free method");
        }
        Index locals = 0;
        if (body.local_signature) {
            const auto& tables = image.tables();
            locals = metadata::i32_locals(tables.blob(tables.column(body.local_signature, 0)));
        }
        return il::verify({body.il, shape.argument_count, locals, body.max_stack, body.init_locals,
                           shape.returns_value, this, bind});
    }

    static il::Binding bind(void* context, ir::Op op, Index token, Index offset) {
        auto& self = *static_cast<Planner*>(context);
        try {
            consume(self.left_.edges, "Plan edge limit exceeded");
            if (op == ir::Op::Call) {
                return self.call(token);
            }
            if (op == ir::Op::LoadStatic || op == ir::Op::StoreStatic) {
                return self.field(token, op == ir::Op::StoreStatic);
            }
            reject(Error::InternalError, "Unknown static binding request");
        } catch (Failure& failure) {
            // The IL offset points into the caller. A target token from a
            // different image would describe the wrong method at this site.
            failure.token = self.table_.method(self.current_).definition.token;
            failure.image_index = self.table_.method(self.current_).definition.image;
            failure.il_offset = offset;
            throw;
        }
    }

    il::Binding call(Index token) {
        const auto id = table_.bind_method(current_, token);
        const auto& source = table_.method(current_);
        const auto& target = table_.method(id);
        check_access(scope_, table_.type(source.owner).definition,
                     table_.type(target.owner).definition, target.flags);
        const auto shape = signature(id);
        if (scope_.image(target.definition.image).method(target.definition.token).name == ".cctor") {
            reject(Error::Unsupported, "Explicit initializer call is outside the static subset");
        }
        add_call(id, token);
        return shape;
    }

    il::Binding field(Index token, bool write) {
        const auto id = table_.bind_field(current_, token);
        const auto& field = table_.field(id);
        const auto& source = table_.method(current_);
        check_access(scope_, table_.type(source.owner).definition,
                     table_.type(field.owner).definition, field.flags);
        // Only ordinary statics with zero-initialized storage. No literals,
        // mapped data or marshaled fields.
        if ((field.flags & 0x3150u) != 0x10u) {
            reject(Error::Unsupported, "Expected ordinary static field storage");
        }
        require_word(field.value);
        if (write && (field.flags & 0x20) && table_.initializer(field.owner) != current_) {
            reject(Error::Unsupported, "Write outside the declaring initializer");
        }
        include_type(field.owner, true, token);
        if (fields_.insert(id).second) {
            if (thread_static(id)) {
                reject(Error::Unsupported, "Thread-local storage requires typed preparation");
            }
            plan_.fields.push_back({id, field.owner});
        }
        return {id};
    }
};

}  // namespace

CallPlan plan_calls(types::InstantiationTable& types, types::MethodId entry, PlanLimits limits) {
    if (types.scope().core_library()) {
        reject(Error::Unsupported, "Framework scope requires typed preparation");
    }
    return Planner(types, limits).plan(entry);
}

}  // namespace novaclr::prepare
