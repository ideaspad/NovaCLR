    // Bind parameters against the reflected declaration, even when a
    // receiver override supplies the body. Private/imported RIDs stay out.
    Value local_method_invoke(Frame& frame, const Instruction& ins, Value method, Value receiver,
                              Value arguments, const MethodInvocation& invoke,
                              const Instruction* callsite, bool wrap, Location site) {
        const auto found = plan_.methods.find(method.bits);
        if (found == plan_.methods.end()) site.error(5, "unplanned local reflection target");
        const auto& fn = found->second;
        const auto& sig = fn.signature;
        const auto rid = method.bits & 0xffffffu;
        if (!rid || rid > plan_.image->methods.size() || fn.method != &plan_.image->methods.at(rid - 1))
            site.error(3, "local reflection method identity mismatch");
        const auto& target = *fn.method;
        const auto& owner = plan_.classes.at(fn.owner);
        const auto result_tag = sig.result == Type{Kind::I32} ? 8u :
            sig.result == Type{} ? 1u : sig.result == Type{Kind::String} ? 14u :
            sig.result == Type{Kind::Object} ? 28u : 0u;
        if (fn.origin || fn.owner_instance || !fn.frame_map || !result_tag ||
            !fn.method_arguments.empty() || !fn.declaring_arguments.empty() ||
            owner.generic || owner.is_interface || owner.value_type || owner.delegate ||
            target.token != method.bits || target.signature_size < 3 || target.name == ".ctor" ||
            target.calling_convention != (sig.instance ? 0x20u : 0u) ||
            (target.flags & 0x417u) != (sig.instance ? 6u : 0x16u) || !target.il_size ||
            target.parameter_count > 16 || target.parameter_count != sig.parameters.size() ||
            (!sig.instance && result_tag != 8) || plan_.image->bytes.at(target.signature_offset + 2) != result_tag)
            site.error(5, "unsupported local reflection target");
        auto body = method.bits;
        if (sig.instance) {
            // TargetException takes precedence over argument count, conversion
            // and missing-value processing. A static method ignores the target.
            if (!receiver.bits || receiver.kind != Kind::Object || !instance(receiver, {Kind::Object, fn.owner}))
                site.error(6, "System.Reflection.TargetException");
            const auto actual = storage_.type(receiver.bits);
            if (delegate_needs_dispatch(target.flags) && actual != fn.owner) {
                if (!plan_.overrides.count(body)) site.error(5, "unplanned local virtual reflection slot");
                body = closed_virtual_target(body, actual, site);
                const auto& selected = plan_.methods.at(body);
                if (selected.origin || selected.owner_instance || !selected.frame_map ||
                    !selected.signature.instance || selected.signature.parameters != sig.parameters ||
                    selected.signature.result != sig.result)
                    site.error(5, "unsupported local virtual reflection target");
            }
        }
        if (arguments.bits && (arguments.kind != Kind::ObjectArray || storage_.type(arguments.bits)))
            site.error(5, "unsupported reflected argument vector");
        const auto count = arguments.bits ? static_cast<size_t>(storage_.length(arguments.bits)) : 0;
        if (count != sig.parameters.size()) site.error(6, "System.Reflection.TargetParameterCountException");

        // Receiver and arity errors leave the invoker cold. Conversion
        // errors occur after preparation, keyed by the reflected declaration
        // and view, not by the implementation selected for this receiver.
        const auto search = prepare_invoker(method, wrap, site);
        const SequenceServiceSite service{&invoke.image(), &invoke.entry(), callsite};
        const auto list = member_queries_.parameters(plan_, image_queries_.rows(*plan_.image),
            method.numeric().bits, member_query::method, field_refs_);
        const auto id = static_cast<uint32_t>(list.bits);
        if (member_queries_.length(id) != count) site.error(3, "reflected parameter list mismatch");
        std::vector<Value> parameters;
        if (sig.instance) parameters.push_back(receiver);
        std::vector<Value> copies(count, Value{0, Kind::Void});
        CallbackFrame pending(callbacks_, arguments, copies);
        for (size_t i = 0; i < count; ++i) {
            const auto index = static_cast<int32_t>(i);
            const auto expected = sig.parameters[i];
            const auto parameter = Value::from(member_queries_.get(id, index));
            const auto& info = member_queries_.parameter_fields(parameter.bits);
            if (parameter.kind != Kind::ReflectedParameter || info.owner != fn.owner || info.position != i ||
                info.type != static_cast<uint32_t>(expected.kind) || expected.token ||
                (expected.kind != Kind::I32 && expected.kind != Kind::Object && expected.kind != Kind::String &&
                 expected.kind != Kind::Decimal && expected.kind != Kind::DateTime))
                site.error(5, "unsupported reflected parameter");
            auto value = read_object_array(arguments, index, site);
            if (value.kind == Kind::Object && value.bits && value.bits == heap_.missing_parameter) {
                value = parameter_default(frame, ins, parameter, site, &invoke.missing(), &service);
                copies[i] = value;
                // Decimal handles are local pool indices. Store a GC object
                // in the actual array slot so those indices cannot alias refs.
                if (value.kind == Kind::BoxedDecimal) {
                    const auto box = storage_.object(0);
                    boxed_array_decimals_.emplace(box, value.bits);
                    copies[i] = {box, Kind::Object};
                }
            }
            if (expected.kind == Kind::I32) {
                parameters.push_back(reflected_integer(value, site));
            } else if (!value.bits) {
                parameters.push_back({0, expected.kind});
            } else if (!instance(value, expected)) {
                site.error(6, "System.ArgumentException");
            } else if (expected.kind == Kind::Decimal) {
                parameters.push_back({value.bits - 1, Kind::Decimal});
            } else if (expected.kind == Kind::DateTime) {
                parameters.push_back(Value::from(boxed_dates_.at(value.bits)));
            } else {
                parameters.push_back(value);
            }
        }
        // Keep converted values and all pending boxes live through a nested
        // collection. Binding failures escape before entering this boundary.
        DelegateBoundary scope(*this, arguments, parameters, search);
        Value result;
        try {
            result = sequence_callback(body, parameters, site, &service);
        } catch (const Raised& fault) {
            scope.redispatch(fault, wrap);
            if (!wrap) throw;
            const auto* reason = "System.Reflection.TargetInvocationException";
            const auto error = exception_id(reason, site);
            exception_types_.at(error - 1).inner = fault.id;
            throw Raised{{6, site.token, site.il, reason, site.image}, error};
        }
        // MethodBaseInvoker publishes substitutions only on successful return.
        for (size_t i = 0; i < count; ++i)
            if (copies[i].kind != Kind::Void)
                write_object_array(arguments, static_cast<int32_t>(i), copies[i], site);
        if (sig.result.kind == Kind::Void) return {0, Kind::Object};
        if (sig.result.kind == Kind::I32) return {storage_.box(result.integer(), Kind::I32), Kind::Object};
        return result;
    }
