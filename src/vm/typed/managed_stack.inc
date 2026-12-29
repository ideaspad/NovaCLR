    // MethodDef tokens belong to one image. Index zero denotes the local
    // image. Registry images outlive this execution and its diagnostic values.
    struct ManagedFrame {
        uint32_t method = 0, file = 0, line = 0, column = 0, il = UINT32_MAX;
        uint32_t image = 0;
        bool builtin = false;
    };
    std::vector<const Image*> stack_images_;
    std::vector<Value> diagnostic_methods_;
    std::vector<ManagedFrame> managed_frames_;
    std::vector<std::vector<uint32_t>> managed_traces_;
    size_t managed_frame_slots_ = 0;

    Value stack_method(uint32_t token, const Image* origin) {
        Value result{token, Kind::ExceptionMethod};
        if (origin && origin != plan_.image) {
            auto it = std::find(stack_images_.begin(), stack_images_.end(), origin);
            if (it == stack_images_.end()) {
                if (stack_images_.size() >= 65536) throw StorageError{7, "stack image limit"};
                stack_images_.push_back(origin);
                result.index = static_cast<uint32_t>(stack_images_.size());
            } else {
                result.index = static_cast<uint32_t>(it - stack_images_.begin()) + 1;
            }
        }
        return result;
    }

    Value stack_method(const Function& fn) {
        const auto& image = fn.origin ? *fn.origin : *plan_.image;
        const auto token = fn.method ? fn.method->token : 0u;
        const auto row = token & 0xffffffu;
        if (token >> 24 != 6 || !row || row > image.methods.size() || &image.methods[row - 1] != fn.method)
            throw StorageError{3, "inconsistent diagnostic frame image"};
        return stack_method(token, fn.origin);
    }

    enum class DispatchFrame {
        Instance, Static, Capture, NullArgument, SetCurrent, SetRemote, CheckedOverflow, Count
    };
    struct DispatchBoundary {
        uint32_t index;
        DispatchFrame method;
        uint32_t il = UINT32_MAX;
    };
    std::array<ManagedFrame, static_cast<size_t>(DispatchFrame::Count)> dispatch_methods_{};

    // A TypeDefOrRef coded index is not portable across implementation
    // assemblies. Validate both sides of Capture as well as Throw(Exception).
    static bool static_dispatch_signature(const metadata::MethodSignatureReader& reader, const Method& method,
                                          DispatchFrame kind) {
        const bool remote = kind == DispatchFrame::SetRemote;
        if (method.calling_convention || method.parameter_count != (remote ? 2u : 1u)) return false;
        const auto tree = reader.read(method.token);
        const auto& slots = tree.signature.children;
        const auto local = [&](const metadata::TypeNode& node, std::string_view ns, std::string_view name) {
            if (node.kind != metadata::ElementType::Class || node.type_token >> 24 != 2 ||
                !node.children.empty()) return false;
            const auto row = node.type_token & 0xffffffu;
            const auto& tables = reader.tables();
            return (tables.get(2, row, 0) & 7u) == 1 && tables.string(tables.get(2, row, 1)) == name &&
                   tables.string(tables.get(2, row, 2)) == ns;
        };
        if (tree.generic_arity || slots.size() != (remote ? 3u : 2u) ||
            !local(slots[1], "System", "Exception")) return false;
        if (kind == DispatchFrame::Static) return slots[0].kind == metadata::ElementType::Void;
        if (kind == DispatchFrame::Capture)
            return local(slots[0], "System.Runtime.ExceptionServices", "ExceptionDispatchInfo");
        return local(slots[0], "System", "Exception") &&
               (!remote || slots[2].kind == metadata::ElementType::String);
    }

    static uint32_t dispatch_token(const Image& core, Location site, DispatchFrame kind,
                                   const metadata::MethodSignatureReader* reader) {
        constexpr uint8_t instance[] = {0x20, 0, 1};
        constexpr uint8_t null_argument[] = {0, 1, 1, 0x0e};
        constexpr uint8_t checked_overflow[] = {0, 0, 1};
        const bool guard = kind == DispatchFrame::NullArgument;
        const bool overflow = kind == DispatchFrame::CheckedOverflow;
        const auto* owner = overflow ? "Internal.Runtime.CompilerHelpers.ThrowHelpers" :
                            guard ? "System.ArgumentNullException" :
                                    "System.Runtime.ExceptionServices.ExceptionDispatchInfo";
        const auto* name = overflow ? "ThrowOverflowException" :
                           kind == DispatchFrame::Capture ? "Capture" :
                           kind == DispatchFrame::SetCurrent ? "SetCurrentStackTrace" :
                           kind == DispatchFrame::SetRemote ? "SetRemoteStackTrace" : "Throw";
        const auto flags = guard || overflow ? 0x13u : reader ? 0x16u : 6u;
        uint32_t token = 0;
        for (const auto& method : core.methods) {
            if (method.type != owner || method.name != name || (method.flags & 0x17u) != flags) continue;
            if (reader) {
                if (!static_dispatch_signature(*reader, method, kind)) continue;
            } else {
                const auto* bytes = guard ? null_argument : overflow ? checked_overflow : instance;
                const auto size = guard ? sizeof(null_argument) : sizeof(instance);
                if (method.signature_size != size ||
                    !std::equal(bytes, bytes + size, core.bytes.data() + method.signature_offset)) continue;
            }
            if (token) site.error(5, "ambiguous dispatch diagnostic method");
            token = method.token;
        }
        if (!token) site.error(5, "missing dispatch diagnostic method");
        return token;
    }

    static uint32_t static_dispatch_token(const Image& core, Location site, DispatchFrame kind) {
        const metadata::PeView pe(core.bytes);
        const metadata::Tables tables(pe);
        const metadata::MethodSignatureReader reader(pe, tables);
        return dispatch_token(core, site, kind, &reader);
    }

    // Project the matching loaded definition for diagnostics only. The
    // existing builtin ran without a managed instruction cursor.
    ManagedFrame dispatch_builtin(Location site, DispatchFrame kind) {
        auto& cached = dispatch_methods_.at(static_cast<size_t>(kind));
        if (cached.method) return cached;
        const Image* core = nullptr;
        uint32_t token = 0;
        try {
            if (plan_.dependencies)
                core = plan_.dependencies->loaded_assembly(*plan_.image, "System.Private.CoreLib",
                    linked_core_identity.substr(0, linked_core_identity.find(", Flags=")));
            if (!core) site.error(5, "dispatch diagnostic requires loaded CoreLib");
            token = kind == DispatchFrame::Instance || kind == DispatchFrame::NullArgument ||
                    kind == DispatchFrame::CheckedOverflow
                ? dispatch_token(*core, site, kind, nullptr) : static_dispatch_token(*core, site, kind);
        } catch (const metadata::ParseError& error) {
            site.error(error.status, error.reason);
        }
        const auto method = stack_method(token, core);
        cached.method = method.bits;
        cached.image = method.index;
        cached.builtin = true;
        return cached;
    }

    ManagedFrame dispatch_frame(Location site, const DispatchBoundary& boundary) {
        auto frame = dispatch_builtin(site, boundary.method);
        if (boundary.il != UINT32_MAX) {
            frame.builtin = false;
            frame.il = boundary.il;
        }
        return frame;
    }

    const Image& stack_image(uint32_t index) const {
        return index ? *stack_images_.at(index - 1) : *plan_.image;
    }

    static bool external_method(Value value) {
        return (value.kind == Kind::ExceptionMethod || value.kind == Kind::MethodInfo) && value.index;
    }

    static bool same_method_image(Value a, Value b, bool definition = false) {
        return (!external_method(a) && !external_method(b)) ||
               (external_method(a) && external_method(b) && a.index == b.index &&
                (definition || (a.high == b.high && a.frame == b.frame && a.count == b.count)));
    }

    // MemberImports' unit keys are local to one lookup. A public Module
    // or Assembly must instead use the same context as the saved MethodBase.
    const Image& imported_member_image(uint32_t id, Location site) const {
        const auto& image = member_queries_.imported_image(id);
        if (!plan_.dependencies || !plan_.dependencies->diagnostic_module(image))
            site.error(5, "unregistered member module");
        return image;
    }

    Value imported_module(uint32_t id, Location site) {
        const auto& image = imported_member_image(id, site);
        return {heap_.domain.contexts.register_image(image, *plan_.image), Kind::RuntimeModule};
    }

    // Generic definitions are scoped to their declaring module. A synthetic
    // closed owner reached through a base edge need not have a local TypeSpec.
    const Module* reflected_module(uint32_t id) const {
        const auto* ref = plan_.dependencies ? plan_.dependencies->reflected_generic(*plan_.image, id) : nullptr;
        if (!ref || !ref->module || !ref->definition || ref->element) return nullptr;
        const auto* image = plan_.dependencies->reflected_image(ref->module);
        const auto* module = image ? plan_.dependencies->diagnostic_module(*image) : nullptr;
        if (!module || !module->classes.count(ref->metadata_owner))
            throw StorageError{5, "missing reflected declaration module"};
        return module;
    }

    uint32_t reflected_type_name(const Module& module, uint32_t id, properties::Id property, Location site) {
        const auto& ref = *plan_.dependencies->reflected_generic(*plan_.image, id);
        const auto name = member_queries_.declaration_name(module, ref.metadata_owner, property, strings_);
        if (property != properties::Id::FullName || ref.arguments.empty()) return name;
        // Only primitive arguments have a module-independent handle here.
        // Read the actual assembly identity, including its version and key.
        const auto* core = plan_.dependencies->loaded_assembly(*plan_.image, "System.Private.CoreLib",
            linked_core_identity.substr(0, linked_core_identity.find(", Flags=")));
        if (!core) site.error(5, "reflected argument requires loaded CoreLib");
        const auto assembly = strings_.text(assembly_display_name(*core, strings_));
        auto text = strings_.text(name);
        text += u'[';
        for (size_t i = 0; i < ref.arguments.size(); ++i) {
            const auto item = std::find_if(std::begin(array_identities), std::end(array_identities),
                [&](const auto& entry) { return static_cast<uint32_t>(entry.element_kind) == ref.arguments[i]; });
            if (item == std::end(array_identities)) site.error(5, "unsupported reflected type name argument");
            if (i) text += u',';
            text += u'[';
            const auto scalar = item->name.substr(0, item->name.size() - 2);
            text.append(scalar.begin(), scalar.end());
            text += u", ";
            text += assembly;
            text += u']';
            if (text.size() > 1048576) site.error(7, "reflected type name limit");
        }
        text += u']';
        return strings_.create(std::move(text));
    }

    Value external_method_property(Value value, properties::Id property, Location site) {
        const auto& image = stack_image(value.index);
        const auto& method = image.methods.at((value.bits & 0xffffffu) - 1);
        if (property == properties::Id::Name)
            return {domain_metadata_string(strings_, method.name), Kind::String};
        if (property == properties::Id::MetadataToken) return {method.token};
        if (property == properties::Id::DeclaringType || property == properties::Id::ReflectedType) {
            if (value.kind == Kind::MethodInfo) {
                if (property == properties::Id::ReflectedType && value.frame) return {value.frame, Kind::RuntimeType};
                if (value.high) return {value.high, Kind::RuntimeType};
            }
            // Diagnostic methods represent the metadata definition even
            // when the throwing frame executed a closed instantiation.
            const auto* module = plan_.dependencies ? plan_.dependencies->diagnostic_module(image) : nullptr;
            if (!module || &module->image != &image || method.token != value.bits)
                site.error(5, "unregistered diagnostic owner");
            return {member_queries_.diagnostic_owner(plan_, *module, method), Kind::RuntimeType};
        }
        if (property == properties::Id::IsCollectible) return Value::number(0);
        if (property == properties::Id::MemberModule) {
            // Never retain an execution-local index or a collectible image
            // in the registry. Verify the exact host registration first.
            if (!plan_.dependencies || !plan_.dependencies->contains_image(image))
                site.error(5, "unregistered diagnostic module");
            return {heap_.domain.contexts.register_image(image, *plan_.image), Kind::RuntimeModule};
        }
        if (method.calling_convention & 0x10u) {
            if (property == properties::Id::MethodIsGenericMethodDefinition ||
                property == properties::Id::MethodContainsGenericParameters)
                return Value::number(!value.count);
        }
        // Type handles are still relative to the calling plan.
        // Never consult that plan for a foreign declaring type or signature.
        if (property != properties::Id::MethodContainsGenericParameters) {
            const auto flag = properties::method_flag(property, method, plan_);
            if (flag >= 0) return Value::number(flag);
        }
        site.error(5, "unprojected external method property");
    }

    Value managed_stack_call(const Call& call, Value receiver, const std::vector<Value>& args, Location site) {
        using Op = managed_stack::Op;
        const auto op = static_cast<Op>(call.id);
        const auto& parameters = call.signature.parameters;
        if (call.owner == managed_stack::method_info) {
            if (!call.signature.instance) {
                const auto source = args.at(0).bits;
                const bool callback = op == Op::FromDelegate;
                if (!source) null_serialization_argument(callback ? "@delegate" : "frame", site);
                Value method{};
                if (callback) {
                    const auto listener = delegates_.listener_at(source, delegates_.invocation_count(source) - 1);
                    if (!listener.method) return {0, Kind::ProcessStartInfo};
                    method = delegate_method(listener, site);
                } else {
                    const auto& frame = managed_frames_.at(source - 1);
                    method = {frame.method, Kind::ExceptionMethod, frame.image};
                }
                const auto token = method.bits;
                if (!token) return {0, Kind::ProcessStartInfo};
                const auto image = method.index;
                if ((token >> 24) != 6 || !(token & 0xffffffu) || (token & 0xffffffu) > stack_image(image).methods.size())
                    site.error(5, "unsupported diagnostic method metadata");
                if (diagnostic_methods_.size() >= 65536) site.error(7, "diagnostic method limit");
                diagnostic_methods_.push_back({token, Kind::ExceptionMethod, image});
                return {static_cast<uint32_t>(diagnostic_methods_.size()), Kind::ProcessStartInfo};
            }
            site.nonnull(receiver);
            const auto value = diagnostic_methods_.at(receiver.bits - 1);
            const auto& image = stack_image(value.index);
            const auto& method = image.methods.at((value.bits & 0xffffffu) - 1);
            if (op == Op::Name) return {domain_metadata_string(strings_, method.name), Kind::String};
            if (op == Op::DeclaringType) return {domain_metadata_string(strings_, method.type), Kind::String};
            return {assembly_display_name(image, strings_), Kind::String};
        }
        if (op == Op::Create) {
            constexpr uint32_t limit = 65536;
            const auto add = [&](ManagedFrame value) {
                if (managed_frames_.size() >= limit) site.error(7, "managed stack frame limit");
                managed_frames_.push_back(value);
                return static_cast<uint32_t>(managed_frames_.size());
            };
            const auto frame_at = [&](size_t skip) {
                ManagedFrame value;
                if (skip >= frames_.size()) return value;
                const auto& live = *frames_[frames_.size() - 1 - skip];
                const auto method = stack_method(*live.function);
                value.method = method.bits;
                value.image = method.index;
                value.il = live.il_offset();
                return value;
            };
            const auto first = parameters.empty() ? Type{} : parameters.front();
            if (call.owner == managed_stack::frame) {
                if (first.kind == Kind::String) {
                    auto value = frame_at(0);
                    value.file = args.at(0).bits;
                    value.line = args.at(1).bits;
                    if (args.size() > 2) value.column = args.at(2).bits;
                    return {add(value), Kind::ProcessStartInfo};
                }
                const auto skip = first == Type{Kind::I32} ? args.front().bits : 0u;
                if (skip > INT32_MAX) site.error(5, "negative stack frame skip enters runtime internals");
                if (!args.empty() && parameters.back().token == 2 && args.back().bits && skip < frames_.size())
                    site.error(5, "managed source symbols unavailable");
                return {add(frame_at(skip)), Kind::ProcessStartInfo};
            }
            if (managed_traces_.size() >= limit) site.error(7, "managed stack trace limit");
            std::vector<uint32_t> trace;
            if (first == managed_stack::frame) {
                trace.push_back(args.at(0).bits);
            } else {
                const bool exception = first.kind == Kind::Exception;
                if (exception && !args.front().bits) null_serialization_argument("e", site);
                const size_t index = exception ? 1 : 0;
                const auto skip = parameters.size() > index && parameters[index] == Type{Kind::I32}
                    ? args.at(index).bits : 0u;
                if (skip > INT32_MAX) {
                    constexpr auto reason = "System.ArgumentOutOfRangeException";
                    const auto id = exception_id(reason, site);
                    auto& error = exception_types_.at(id - 1);
                    error.parameter = strings_.create(u"skipFrames");
                    error.message = exception_text(strings_, reason, 0, error.parameter);
                    throw Raised{{6, site.token, site.il, reason}, id};
                }
                const auto* saved = exception ? &exception_types_.at(args.at(0).bits - 1) : nullptr;
                const auto count = saved ? saved->trace_frames.size() + saved->dispatch_boundaries.size()
                                         : frames_.size();
                if (args.size() > index && parameters.back().token == 2 && args.back().bits && skip < count)
                    site.error(5, "managed source symbols unavailable");
                // Charge both tables before materializing any part of the
                // snapshot. An oversized trace cannot publish a short prefix.
                const auto needed = skip < count ? count - skip : 0u;
                if (needed > limit - managed_frames_.size()) site.error(7, "managed stack frame limit");
                if (needed > limit - managed_frame_slots_) site.error(7, "managed stack trace size limit");
                if (saved && saved->trace_frames.size() != saved->trace_offsets.size())
                    site.error(3, "inconsistent saved diagnostic trace");
                trace.reserve(needed);
                size_t boundary = 0;
                if (saved) {
                    const auto& positions = saved->dispatch_boundaries;
                    const auto first_boundary = std::lower_bound(positions.begin(), positions.end(), skip,
                        [](DispatchBoundary edge, uint32_t position) { return edge.index < position; });
                    boundary = first_boundary - positions.begin();
                }
                for (size_t i = skip; i < count; ++i) {
                    if (!saved) {
                        trace.push_back(add(frame_at(i)));
                    } else if (boundary < saved->dispatch_boundaries.size() &&
                               saved->dispatch_boundaries[boundary].index == i) {
                        trace.push_back(add(dispatch_frame(site, saved->dispatch_boundaries[boundary])));
                        ++boundary;
                    } else {
                        const auto method = stack_method(*saved->trace_frames.at(i - boundary));
                        ManagedFrame value;
                        value.method = method.bits;
                        value.image = method.index;
                        value.il = saved->trace_offsets.at(i - boundary);
                        trace.push_back(add(value));
                    }
                }
            }
            if (trace.size() > limit - managed_frame_slots_) site.error(7, "managed stack trace size limit");
            managed_frame_slots_ += trace.size();
            managed_traces_.push_back(std::move(trace));
            return {static_cast<uint32_t>(managed_traces_.size()), Kind::ProcessStartInfo};
        }
        const auto object = call.signature.instance ? receiver : args.at(0);
        site.nonnull(object);
        if (call.owner == managed_stack::trace) {
            const auto& trace = managed_traces_.at(object.bits - 1);
            if (op == Op::Count) return {static_cast<uint32_t>(trace.size())};
            const auto index = args.at(0).bits;
            return {index < trace.size() ? trace.at(index) : 0u, Kind::ProcessStartInfo};
        }
        const auto& value = managed_frames_.at(object.bits - 1);
        switch (op) {
        case Op::File: return {value.file, Kind::String};
        case Op::Line: return {value.line};
        case Op::Column: return {value.column};
        case Op::Method: return {value.method, Kind::ExceptionMethod, value.image};
        case Op::HasSource: return Value::number(value.file != 0);
        case Op::HasMethod: return Value::number(value.method != 0);
        case Op::IL: case Op::HasIL:
            if (value.builtin) return {op == Op::IL ? UINT32_MAX : 0u};
            if (value.method && value.il == UINT32_MAX) site.error(5, "saved frame has no IL offset");
            return {op == Op::IL ? value.il : static_cast<uint32_t>(value.il != UINT32_MAX)};
        case Op::Native:
            if (value.method) site.error(5, "managed frame has no native offset");
            return Value::number(-1);
        default: site.error(3, "invalid managed stack operation");
        }
    }
