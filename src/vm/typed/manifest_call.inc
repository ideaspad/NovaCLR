    struct NamespaceScope {
        Plan metadata;
        LinkedTypeQuery::Runtime runtime;
    };
    std::map<const Image*, NamespaceScope> namespace_scopes_;

    LinkedTypeQuery::Result namespace_query(const LinkedTypeQuery& query, uint32_t type,
                                            const interp::Options& options, LinkedTypeQuery::Trace* events) {
        if (PrivateImages::type(type))
            return heap_.private_images.linked_property(heap_.domain.contexts, query, type, options, events);
        if (CoreClasses::projected(type))
            return core_classes_.type_namespace(query, type, options, events);
        if (member_query::imported_type(type) || registered_type(type)) {
            // Both registration mechanisms use registry-local handles, never
            // a TypeDef in the caller or CoreLib. Capture the declaring chain
            // in that exact module, then interpret GetRootElementType and
            // GetNamespace using the same per-image RuntimeTypeCache.
            const Module* owner = nullptr;
            uint32_t token = 0;
            if (member_query::imported_type(type)) {
                owner = &member_queries_.imported_definition(type, token);
            } else if (plan_.dependencies) {
                owner = plan_.dependencies->registered_owner(type & 0xffffffu);
                token = plan_.dependencies->registered_definition(type & 0xffffffu);
            }
            if (!owner || !owner->classes.count(token))
                throw StorageError{5, "missing registered namespace owner"};
            auto& scope = namespace_scopes_[&owner->image];
            scope.metadata.image = &owner->image;
            auto enclosing = token;
            while (enclosing && !scope.metadata.classes.count(enclosing)) {
                if (scope.metadata.classes.size() >= 1024)
                    throw StorageError{7, "namespace projection limit"};
                const auto& cls = owner->classes.at(enclosing);
                scope.metadata.classes.emplace(enclosing, cls);
                enclosing = cls.enclosing;
            }
            const auto rank = registered_rank(type);
            const auto local = rank ? struct_matrix_type(token, rank).token : token;
            return query.execute(scope.metadata, scope.runtime, local, options, events);
        }
        if (!type_runtime_) type_runtime_ = std::make_unique<LinkedTypeQuery::Runtime>();
        return query.execute(plan_, *type_runtime_, type, options, events);
    }

    // Keep the operands on the caller's scanned stack during nested
    // ResourceResolve callbacks, even after their load context requested unload.
    void manifest_call(Frame& frame, const Instruction& ins, const Call& bound, Location site) {
        const auto* graph = plan_.dependencies ? plan_.dependencies->manifest(*plan_.image, ins.operand) : nullptr;
        const auto size = frame.stack.size();
        const auto arity = graph && graph->namespaced() ? 3u : 2u;
        if (!graph || size < arity || ins.op != 0x6f || bound.method != ins.operand)
            site.error(3, "invalid manifest dispatch site");
        const auto receiver = frame.stack[size - arity];
        const auto type = arity == 3 ? frame.stack[size - 2] : Value{0, Kind::RuntimeType};
        const auto name = frame.stack[size - 1];
        site.nonnull(receiver);
        if (receiver.kind != Kind::AssemblyContext || (type.bits && type.kind != Kind::RuntimeType) ||
            (name.bits && name.kind != Kind::String)) site.error(3, "invalid manifest call operands");
        heap_.domain.contexts.image_of(receiver.bits, *plan_.image);
        if (frames_.size() >= depth_ || !remaining_) site.error(7, "manifest depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());
        LinkedManifest::Trace trace;
        LinkedManifest::Invoke invoke;
        ManifestEntry file{};
        invoke.lookup = [&](uint32_t requester, uint32_t key, uint32_t active) {
            // ResourceResolve may re-enter the interpreter while all managed
            // callers up to the QCall are still live.
            if (requester != receiver.bits || !active || active > available)
                site.error(3, "invalid resource lookup state");
            struct Depth {
                uint32_t& limit;
                uint32_t saved;
                ~Depth() { limit = saved; }
            } reserved{depth_, depth_};
            depth_ -= active;
            try {
                file = resource_file(requester, key, site);
            } catch (const io_record::BadArgument& e) {
                const auto id = exception_id(e.type, site);
                if (!e.name.empty()) exception_types_.at(id - 1).parameter = strings_.create(e.name);
                throw Raised{{6, site.token, site.il, e.type}, id};
            }
            if (file.range.size > UINT32_MAX) site.error(7, "resource too large");
            return LinkedManifest::Region{file.assembly, static_cast<uint32_t>(file.range.size)};
        };
        invoke.publish = [&](LinkedManifest::Region region, uint32_t requester) {
            if (!region.assembly || requester != receiver.bits || region.assembly != file.assembly ||
                region.size != file.range.size) site.error(3, "resource stream identity mismatch");
            return publish_manifest_stream(file, site).bits;
        };
        invoke.type_namespace = [&](const LinkedTypeQuery& query, uint32_t handle, uint32_t depth) {
            interp::Options options;
            options.max_depth = depth;
            options.budget = remaining_;
            LinkedTypeQuery::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
            LinkedTypeQuery::Trace captured;
            events = &captured;
#endif
            const auto result = namespace_query(query, handle, options, events);
            const auto& outcome = result.execution;
            remaining_ -= outcome.steps;
#ifdef NOVACLR_BCL_AUDIT
            for (const auto& event : captured) {
                const std::string_view kind = event.kind;
                if (kind == "enter" || kind == "service")
                    trace(*event.caller, *event.site, *event.callee, nullptr);
                if (kind != "service") trace(*event.caller, *event.site, *event.callee, event.kind);
            }
#endif
            if (outcome.status)
                throw ir::Error{outcome.status, outcome.method->token, outcome.il_offset, outcome.reason, outcome.image};
            return result.value ? strings_.create(result.message) : 0u;
        };
        invoke.raise_null = [&](uint32_t parameter) {
            const auto id = exception_id("System.ArgumentNullException", site);
            exception_types_.at(id - 1).parameter = parameter;
            throw Raised{{6, site.token, site.il, "System.ArgumentNullException"}, id};
        };
#ifdef NOVACLR_BCL_AUDIT
        const auto& image = graph->image();
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, edge.il, edge.op, edge.operand);
                return;
            }
            const auto* digest = image.sha256.data();
            priority_linked(digest, caller.token, edge.il, edge.operand, digest, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        linked_event(frame, ins, image, graph->target(), "enter");
#endif
        uint32_t result = 0;
        try {
            result = graph->execute(receiver.bits, type.bits, name.bits, strings_, chars_, remaining_,
                                    available, invoke, trace);
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(frame, ins, image, graph->target(), "unwind");
#endif
            if (error.image != &graph->image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        } catch (...) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(frame, ins, image, graph->target(), "unwind");
#endif
            throw;
        }
#ifdef NOVACLR_BCL_AUDIT
        linked_event(frame, ins, image, graph->target(), "return");
        priority_trace(graph->target().type.c_str(), graph->target().name.c_str(), frame.function->method->token,
                       ins.il, 0x20000u, graph->target().token);
#endif
        frame.stack.resize(size - arity);
        frame.stack.push_back({result, Kind::IoRecord});
    }
