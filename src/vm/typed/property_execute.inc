    Value reflected_integer(Value value, Location site) {
        if (!value.bits) return Value::number(0);
        if (value.kind != Kind::Object) site.error(6, "System.ArgumentException");
        const auto tag = storage_.type(value.bits);
        const auto kind = boxed_kind(tag);
        if (kind != Kind::I32 && kind != Kind::I8 && kind != Kind::U8 &&
            kind != Kind::I16 && kind != Kind::U16 && kind != Kind::Character)
            site.error(6, "System.ArgumentException");
        return Value::number(storage_.unbox(value.bits, kind));
    }

    // Included inside Execution. The abstract slot may call only verified,
    // public accessors in the current plan and its registered images.
    Value property_dispatch(Frame& frame, const Instruction& ins, const std::array<Value, 7>& slots,
                            const PropertyInvocation& invoke, const SequenceServiceSite& service, Location site) {
        const bool write = invoke.write();
        const size_t flags = 2u + write;
        // Visibility is checked on the selected accessor, independently of
        // the caller's optional Instance, Static and Public binding flags.
        constexpr uint32_t public_flags = 0x04u | 0x08u | 0x10u;
        constexpr uint32_t no_wrap = 0x02000000u;
        if (slots[flags].kind != Kind::I32 || (slots[flags].bits & ~(public_flags | no_wrap)) ||
            slots[flags + 1].bits || slots[flags + 3].bits)
            site.error(5, "unsupported property binding options");
        const auto access = member_queries_.accessor(plan_, image_queries_.rows(*plan_.image),
                                                     slots[0].numeric().bits, write);
        // A static call has no this slot. Reflection ignores its target
        // even if it is non-null or belongs to an unrelated class.
        const bool has_this = access.signature[0] == 0x20;
        if (has_this && (slots[flags].bits & 0x08u)) site.error(5, "unsupported property binding options");
        const auto target = slots[1];
        if (has_this && (!target.bits || target.kind != Kind::Object ||
                         !instance(target, {Kind::Object, access.owner})))
            site.error(6, "System.Reflection.TargetException");
        auto method = access.method;
        if (access.dispatch) {
            const auto& overrides = plan_.overrides.at(method);
            const auto body = overrides.find(storage_.type(target.bits));
            if (body == overrides.end()) site.error(5, "unplanned virtual property receiver");
            method = body->second;
            if (const auto* reason = dispatch_fault(method)) site.error(6, reason);
        }
        const auto found = plan_.methods.find(method);
        if (found == plan_.methods.end()) site.error(3, "missing property implementation");
        const auto& fn = found->second;
        // The override must preserve the entire token-free signature,
        // including the order of mixed indices and the final setter value.
        const auto& image = fn.origin ? *fn.origin : *plan_.image;
        if (!fn.frame_map || !fn.method || fn.signature.instance != has_this ||
            (has_this && !instance(target, {Kind::Object, fn.owner})) ||
            fn.method->signature_size != access.signature.size() ||
            !std::equal(access.signature.begin(), access.signature.end(),
                        image.bytes.data() + fn.method->signature_offset) ||
            fn.signature.parameters.size() != access.arity ||
            fn.signature.result != Type{write ? Kind::Void : access.value} ||
            !std::equal(fn.signature.parameters.begin(), fn.signature.parameters.end(), access.signature.begin() + 3,
                        [&](Type arg, uint8_t tag) {
                            if (tag == 0x13)
                                return write && !has_this && fn.declaring_arguments.size() == 1 &&
                                       arg == fn.declaring_arguments.front() && arg == Type{access.value};
                            return arg == Type{property_signature::value(tag)};
                        }))
            site.error(3, "invalid property implementation");
        const auto indices = slots[flags + 2];
        if (indices.bits && indices.kind != Kind::ObjectArray) site.error(5, "unsupported property index array");
        const auto count = indices.bits ? static_cast<size_t>(storage_.length(indices.bits)) : 0u;
        if (fn.signature.parameters.size() != count + write)
            site.error(6, "System.Reflection.TargetParameterCountException");
        // A virtual property prepares the accessor from the reflected
        // declaration. The selected override supplies the body only.
        const bool wrap = !(slots[flags].bits & no_wrap);
        const auto declaration = reflected_method_info(Value::from({Kind::MethodInfo, access.declaration}));
        const auto search = prepare_invoker(declaration, wrap, site);
        // Use the declared accessor's Param rows and CoreLib's actual
        // HandleTypeMissing graph, including for an object-valued setter.
        std::vector<Value> copies;
        CallbackFrame pending(callbacks_, indices, copies);
        uint32_t list = 0;
        const auto substitute = [&](Value input, size_t i) {
            if (input.kind != Kind::Object || !input.bits || input.bits != heap_.missing_parameter) return input;
            if (!list) {
                const auto args = member_queries_.parameters(plan_, image_queries_.rows(*plan_.image),
                    access.declaration, member_query::method, field_refs_);
                list = static_cast<uint32_t>(args.bits);
                if (member_queries_.length(list) != access.arity)
                    site.error(3, "property parameter list mismatch");
                copies.resize(access.arity, Value{0, Kind::Void});
            }
            const auto parameter = Value::from(member_queries_.get(list, static_cast<int32_t>(i)));
            copies[i] = parameter_default(frame, ins, parameter, site, &invoke.missing(), &service);
            return copies[i];
        };
        std::vector<Value> parameters;
        if (has_this) parameters.push_back(target);
        for (size_t i = 0; i < access.arity; ++i) {
            const auto input = i < count ? read_object_array(indices, static_cast<int32_t>(i), site) : slots[2];
            const auto value = substitute(input, i);
            const auto expected = fn.signature.parameters[i];
            if (expected.kind == Kind::I32) parameters.push_back(reflected_integer(value, site));
            else {
                if (!instance(value, expected)) site.error(6, "System.ArgumentException");
                parameters.push_back(value.bits ? value : Value{0, expected.kind});
            }
        }
        // Binding failures precede this boundary. Keep the converted
        // arguments and original indices live through filters and cleanup.
        DelegateBoundary scope(*this, indices, parameters, search);
        Value result;
        try {
            result = enter(method, parameters, site);
        } catch (const Raised& fault) {
            scope.redispatch(fault, wrap);
            if (!wrap) throw;
            const auto* reason = "System.Reflection.TargetInvocationException";
            const auto id = exception_id(reason, site);
            exception_types_.at(id - 1).inner = fault.id;
            throw Raised{{6, site.token, site.il, reason}, id};
        }
        // SetValue builds a private argument vector with the assigned
        // value appended. Only successful getters publish substitutions.
        if (write) return {0, Kind::Void};
        for (size_t i = 0; i < copies.size(); ++i)
            if (copies[i].kind != Kind::Void)
                write_object_array(indices, static_cast<int32_t>(i), copies[i], site);
        if (access.value == Kind::I32) return {storage_.box(result.integer(), Kind::I32), Kind::Object};
        return result;
    }

    void property_call(Frame& frame, const Instruction& ins, const Call& bound, Value receiver,
                       const std::vector<Value>& args, Location site) {
        const auto* edge = plan_.dependencies ? plan_.dependencies->property_site(*plan_.image, ins.operand) : nullptr;
        if (!edge || bound.method != ins.operand || receiver.kind != Kind::ReflectedProperty ||
            args.size() != edge->entry().parameter_count || ins.op != 0x6f)
            site.error(3, "invalid reflected property site");
        const auto dispatch = [&](const std::array<Value, 7>& slots, const Method& source,
                                  const Instruction* callsite) {
            return property_dispatch(frame, ins, slots, *edge, {&edge->image(), &source, callsite}, site);
        };
        const auto value = reflection_call(frame, ins, receiver, args, site, edge, dispatch);
        if (bound.signature.result.kind != Kind::Void) frame.stack.push_back(value);
    }

    uint32_t missing_parameter() {
        if (!heap_.missing_parameter) heap_.missing_parameter = storage_.object(0);
        return heap_.missing_parameter;
    }

    Value parameter_default(Frame& frame, const Instruction& ins, Value receiver, Location site,
                            const ParameterDefaultInvocation* graph, const SequenceServiceSite* origin = nullptr) {
        const auto method = member_queries_.parameter_fields(receiver.bits).private_method;
        const auto* source = method ? &heap_.private_images.parameter_module(heap_.domain.contexts, method) : nullptr;
        const auto data = member_queries_.parameter_constant(plan_, image_queries_.rows(*plan_.image),
                                                             receiver.bits, source);
        using Request = ParameterDefaultInvocation::Request;
        const auto access = [&](Request request, Kind kind, uint64_t bits, uint64_t upper = 0) -> uint64_t {
            switch (request) {
            case Request::Resource: {
                auto key = std::make_pair(graph->image().sha256, graph->literal(static_cast<uint32_t>(bits)));
                auto& cache = heap_.linked_resources;
                const auto found = cache.find(key);
                if (found != cache.end()) return found->second;
                if (cache.size() >= 256) site.error(7, "linked resource count limit");
                const auto value = strings_.create(linked_resource(graph->module(), key.second));
                cache.emplace(std::move(key), value);
                return value;
            }
            case Request::LiteralString: return strings_.create(graph->literal(static_cast<uint32_t>(bits)));
            case Request::RaiseArgument: {
                const auto* reason = "System.ArgumentException";
                const auto id = exception_id(reason, site);
                auto& error = exception_types_.at(id - 1);
                error.parameter = static_cast<uint32_t>(upper);
                error.hresult = static_cast<uint32_t>(upper >> 32);
                error.original = static_cast<uint32_t>(bits);
                error.message = exception_text(strings_, reason, error.original, error.parameter);
                throw Raised{{6, site.token, site.il, reason, site.image}, id};
            }
            case Request::Token: return data.token;
            case Request::Flags: return data.flags;
            case Request::EnumType: return data.enum_token;
            case Request::Budget: return remaining_;
            case Request::Charge:
                if (bits > remaining_) site.error(7, "parameter move instruction limit");
                remaining_ -= bits;
                return 0;
            case Request::DeclaredKind: return data.type;
            case Request::ByRef: return member_query::byref_element(data.type);
            case Request::NoDefault: return member_queries_.parameter_fields(receiver.bits).no_default;
            case Request::CacheNoDefault:
                if (data.tag || data.attribute_tag) site.error(3, "invalid parameter cache write");
                member_queries_.cache_no_default(receiver.bits);
                return 0;
            case Request::AttributeTag: return data.attribute_tag;
            case Request::Argument:
                if (!data.attribute_tag || bits >= (data.attribute_tag == 10 ? 1u : 5u))
                    site.error(3, "invalid parameter attribute argument");
                return data.arguments[static_cast<size_t>(bits)];
            case Request::DateBox: {
                if (data.type != static_cast<uint32_t>(Kind::DateTime) || data.attribute_tag != 10)
                    site.error(3, "invalid date parameter box");
                const auto id = storage_.object(0);
                boxed_dates_[id] = {Kind::DateTime, bits};
                return id;
            }
            case Request::DecimalBox: {
                if (data.type != static_cast<uint32_t>(Kind::Decimal) ||
                    (data.attribute_tag != 8 && data.attribute_tag != 9))
                    site.error(3, "invalid decimal parameter box");
                const auto value = decimals_.from_bits({static_cast<uint32_t>(bits),
                    static_cast<uint32_t>(bits >> 32), static_cast<uint32_t>(upper),
                    static_cast<uint32_t>(upper >> 32)});
                return value.bits + 1;
            }
            case Request::Literal: return data.bits;
            case Request::TextLength: return data.text.size();
            case Request::Tag: return data.tag;
            case Request::Text: return strings_.create(data.text);
            case Request::Empty: return strings_.create(u"");
            case Request::DbNull: return storage_.db_null();
            case Request::Missing: return missing_parameter();
            case Request::Box: case Request::EnumBox: {
                if (data.tag < 2 || data.tag > 13 || member_query::member_scalar(data.tag) != static_cast<uint32_t>(kind) ||
                    (request == Request::EnumBox && !data.enum_token) ||
                    (static_cast<uint32_t>(kind) != data.type && data.type != static_cast<uint32_t>(Kind::Object)))
                    site.error(3, "invalid parameter box identity");
                const auto id = kind == Kind::I64 || kind == Kind::U64 || kind == Kind::F32 || kind == Kind::F64
                    ? storage_.box_i64(bits, kind)
                    : storage_.box(interp::signed_bits(static_cast<uint32_t>(bits)), kind);
                if (request == Request::EnumBox) boxed_enums_.emplace(id, data.enum_token);
                return id;
            }
            default: site.error(3, "invalid parameter default service");
            }
        };
        const ParameterDefaultInvocation::Provider<decltype(access)> provider{access, heap_.parameter_statics};
        return reflection_call(frame, ins, receiver, {}, site, graph, provider, origin);
    }

    Value index_parameters(Frame& frame, const Instruction& ins, Value receiver, Location site,
                           const IndexParameterInvocation* graph) {
        using Request = IndexParameterInvocation::Request;
        const auto& local = image_queries_.rows(*plan_.image);
        const auto access = [&](Request request, uint64_t a, uint64_t b, uint64_t c,
                                const IndexParameterInvocation::Draft* draft) -> uint64_t {
            switch (request) {
            case Request::PropertyCache: return member_queries_.cached_property_parameters(a);
            case Request::StorePropertyCache:
                member_queries_.cache_property_parameters(a, static_cast<uint32_t>(b));
                return 0;
            case Request::PropertyAccessor: return member_queries_.property_accessor(local, a, b != 0);
            case Request::MethodCache: return member_queries_.cached_method_parameters(a);
            case Request::StoreMethodCache:
                member_queries_.cache_method_parameters(a, static_cast<uint32_t>(b));
                return 0;
            case Request::MethodParameters:
                return member_queries_.index_accessor_parameters(plan_, local, a, b, c != 0, field_refs_);
            case Request::EmptyArray: return member_queries_.empty_parameters();
            case Request::StoreEmptyArray:
                member_queries_.set_empty_parameters(static_cast<uint32_t>(a));
                return 0;
            case Request::NewArray: return member_queries_.new_parameters(static_cast<uint32_t>(a));
            case Request::ArrayLength: return member_queries_.length(static_cast<uint32_t>(a));
            case Request::ArrayGet:
                return member_queries_.get(static_cast<uint32_t>(a), static_cast<int32_t>(b)).bits;
            case Request::ArraySet:
                member_queries_.set_element(static_cast<uint32_t>(a), static_cast<int32_t>(b),
                                            c ? Kind::ReflectedParameter : Kind::Null, static_cast<uint32_t>(c));
                return 0;
            case Request::CopyArray:
                member_queries_.copy_parameters(static_cast<uint32_t>(a), static_cast<uint32_t>(b),
                                                static_cast<uint32_t>(c));
                return 0;
            case Request::ParamName:
                return member_queries_.parameter_fields(static_cast<uint32_t>(a)).name.empty() ? 0u : 1u;
            case Request::ParamType:
                return member_queries_.parameter_fields(static_cast<uint32_t>(a)).type;
            case Request::ParamPosition:
                return member_queries_.parameter_fields(static_cast<uint32_t>(a)).position;
            case Request::ParamFlags:
                return member_queries_.parameter_fields(static_cast<uint32_t>(a)).flags;
            case Request::ParamToken:
                return 0x08000000u | member_queries_.parameter_fields(static_cast<uint32_t>(a)).row_id;
            case Request::CommitParameter:
                if (!draft) site.error(3, "missing index parameter draft");
                return member_queries_.create_property_parameter(*draft);
            default:
                site.error(3, "invalid index parameter service");
            }
        };
        return reflection_call(frame, ins, receiver, {}, site, graph, access);
    }

    void parameter_call(Frame& frame, const Instruction& ins, const Call& bound, Value receiver,
                        const std::vector<Value>& args, Location site) {
        const auto* edge = plan_.dependencies ? plan_.dependencies->parameter_site(*plan_.image, ins.operand) : nullptr;
        if (!edge || bound.method != ins.operand || !args.empty() || ins.op != 0x6f ||
            (receiver.kind != bound.owner.kind && !(edge->method_parameters() && receiver.kind == Kind::ReflectedCtor)))
            site.error(3, "invalid parameter query site");
        if (const auto* graph = edge->defaults()) {
            frame.stack.push_back(parameter_default(frame, ins, receiver, site, graph));
            return;
        }
        if (const auto* graph = edge->indices()) {
            frame.stack.push_back(index_parameters(frame, ins, receiver, site, graph));
            return;
        }
        using Source = ParameterInvocation::Source;
        const auto read = [&](Source source, Value self) -> Value {
            if (source == Source::Arguments && external_method(self)) {
                const auto& image = stack_image(self.index);
                const auto* module = plan_.dependencies->diagnostic_module(image);
                if (!module || &module->image != &image || self.count || boxed_method_info(self))
                    site.error(5, "unsupported imported parameter source");
                return Value::from(member_queries_.method_parameters(*module, self.bits, {self.kind}, 0, field_refs_));
            }
            if (source == Source::Arguments && PrivateImages::method(self.bits)) {
                const auto& images = heap_.private_images;
                const auto& module = images.parameter_module(heap_.domain.contexts, self.bits);
                const auto token = images.definition(self.bits).token;
                return Value::from(member_queries_.method_parameters(module, token, {self.kind}, self.bits, field_refs_));
            }
            if (source == Source::Arguments || source == Source::Indices)
                return Value::from(member_queries_.parameters(plan_, image_queries_.rows(*plan_.image),
                                   self.numeric().bits, {self.kind}, field_refs_));
            const auto& data = member_queries_.parameter_fields(self.bits);
            if (data.private_method) heap_.private_images.parameter_module(heap_.domain.contexts, data.private_method);
            switch (source) {
            case Source::Name:
                return {data.name.empty() ? 0u : domain_metadata_string(strings_, data.name), Kind::String};
            case Source::Attributes: return {data.flags};
            case Source::Class: return {data.type, Kind::RuntimeType};
            case Source::Position: return {data.position};
            case Source::Token: return {0x08000000u | data.row_id};
            default: site.error(3, "invalid reflected parameter field");
            }
        };
        frame.stack.push_back(reflection_call(frame, ins, receiver, args, site, edge, read));
    }

    template<class Edge, class Dispatch>
    Value reflection_call([[maybe_unused]] Frame& frame, [[maybe_unused]] const Instruction& ins, Value receiver,
                          const std::vector<Value>& args, Location site, const Edge* edge, Dispatch dispatch,
                          [[maybe_unused]] const SequenceServiceSite* origin = nullptr) {
        if (frames_.size() + edge->depth() >= depth_) site.error(7, "reflection call depth limit");
        CallbackFrame roots(callbacks_, receiver, args);
        struct WrapperDepth {
            uint32_t& limit;
            uint32_t original;
            ~WrapperDepth() { limit = original; }
        } guard{depth_, depth_};
        depth_ -= static_cast<uint32_t>(edge->depth());
        const auto tick = [&](const Method& fn, const Instruction& op) {
            if (!remaining_) throw ir::Error{7, fn.token, op.il, "instruction limit", &edge->image()};
            --remaining_;
#ifdef NOVACLR_PRIORITY_TRACE
            if (op.op == 0x6f) trace_site(edge->image(), fn, op.il, op.op, op.operand);
#endif
        };
#ifdef NOVACLR_BCL_AUDIT
        // Preserve the same callback edge when a local property hides an
        // imported declaration. Restore the caller's state on every exit.
        struct TraceScope {
            bool& active;
            bool previous;
            ~TraceScope() { active = previous; }
        } trace{frame.imported_trace, frame.imported_trace};
        frame.imported_trace = true;
        const auto event = [&](const Method& source, const Instruction& op, const Method& target, const char* stage) {
            const auto* digest = edge->image().sha256.data();
            priority_linked(digest, source.token, op.il, op.operand, digest,
                            target.token, target.type.c_str(), target.name.c_str(), stage);
        };
        const auto record = [&](const char* stage, const char* callback) {
            if (!origin) linked_event(frame, ins, edge->image(), edge->entry(), stage);
            else if (origin->instruction) event(*origin->method, *origin->instruction, edge->entry(), callback);
            else linked_event(frame, ins, edge->image(), edge->entry(), callback);
        };
        record(edge->depth() ? "enter" : "service", "callback");
        try {
#else
        const auto event = [](const Method&, const Instruction&, const Method&, const char*) {};
#endif
            const auto value = edge->execute(receiver, args, tick, event, dispatch);
#ifdef NOVACLR_BCL_AUDIT
            if (edge->depth()) record("return", "callback-return");
#endif
            return value;
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            if (edge->depth()) record("unwind", "callback-unwind");
            throw;
        }
#endif
    }
