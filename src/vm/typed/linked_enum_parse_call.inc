    // Keep caller arguments on the scanned stack until the linked System.Enum
    // CoreLib IL completes. Preserve enum_names interning for ReferenceEquals
    // compatibility and tag returned enum arrays for Array.GetValue / castclass.
    void linked_enum_parse_call(Frame& frame, const Instruction& ins, const Call& bound, Location site,
                                const LinkedEnumParse& graph) {
        const auto& target = graph.target();
        const auto& sig = bound.signature;
        const size_t arity = sig.parameters.size();
        const size_t total = arity + (sig.instance ? 1u : 0u);
        const size_t size = frame.stack.size();
        if ((ins.op != 0x28 && !(sig.instance && ins.op == 0x6f)) || ins.constraint || ins.tail ||
            bound.method != ins.operand || arity != target.parameter_count || size < total)
            site.error(3, "invalid linked enum parse dispatch");
        const size_t first = size - total;

        auto kind_to_elem = [](Kind k) -> uint8_t {
            switch (k) {
            case Kind::Boolean: return 0x02u;
            case Kind::Character: return 0x03u;
            case Kind::I8: return 0x04u;
            case Kind::U8: return 0x05u;
            case Kind::I16: return 0x06u;
            case Kind::U16: return 0x07u;
            case Kind::I32: return 0x08u;
            case Kind::U32: return 0x09u;
            case Kind::I64: return 0x0au;
            case Kind::U64: return 0x0bu;
            case Kind::F32: return 0x0cu;
            case Kind::F64: return 0x0du;
            case Kind::String: return 0x0eu;
            default: return 0x1cu;
            }
        };

        auto elem_to_kind = [](uint8_t et) -> Kind {
            switch (et) {
            case 0x02u: return Kind::Boolean;
            case 0x03u: return Kind::Character;
            case 0x04u: return Kind::I8;
            case 0x05u: return Kind::U8;
            case 0x06u: return Kind::I16;
            case 0x07u: return Kind::U16;
            case 0x08u: return Kind::I32;
            case 0x09u: return Kind::U32;
            case 0x0au: return Kind::I64;
            case 0x0bu: return Kind::U64;
            default: return Kind::I32;
            }
        };

        if (!dynamic_module_) dynamic_module_ = std::make_unique<Module>(*plan_.image);

        auto pack_box = [&](const Value& val) -> LinkedEnumParse::BoxData {
            LinkedEnumParse::BoxData b{};
            if (!val.bits || val.kind == Kind::Null) return b;
            if (val.kind == Kind::String) {
                b.present = true;
                b.is_string = true;
                b.elem_tag = 0x0eu;
                b.string_id = val.bits;
                return b;
            }
            if (val.kind == Kind::Object) {
                if (const auto eit = boxed_enums_.find(val.bits); eit != boxed_enums_.end()) {
                    const uint32_t etok = eit->second;
                    Kind ukind = Kind::I32;
                    if (const auto uit = plan_.enum_underlying.find(etok); uit != plan_.enum_underlying.end()) {
                        ukind = uit->second;
                    } else if (const auto* shape = enum_array_storage(*dynamic_module_, etok)) {
                        ukind = shape->element_kind;
                    }
                    b.present = true;
                    b.is_enum = true;
                    b.type_token = etok;
                    b.elem_tag = kind_to_elem(ukind);
                    b.raw_bits = boxable(ukind)
                        ? static_cast<uint64_t>(static_cast<uint32_t>(storage_.unbox(val.bits, ukind)))
                        : storage_.unbox_i64(val.bits, ukind);
                    return b;
                }
                for (const Kind pk : {Kind::Boolean, Kind::Character, Kind::I8, Kind::U8,
                                      Kind::I16, Kind::U16, Kind::I32, Kind::U32}) {
                    if (storage_.boxed(val.bits, pk)) {
                        b.present = true;
                        b.elem_tag = kind_to_elem(pk);
                        b.raw_bits = static_cast<uint64_t>(static_cast<uint32_t>(storage_.unbox(val.bits, pk)));
                        return b;
                    }
                }
                for (const Kind pk : {Kind::I64, Kind::U64, Kind::F32, Kind::F64}) {
                    if (storage_.boxed(val.bits, pk)) {
                        b.present = true;
                        b.elem_tag = kind_to_elem(pk);
                        b.raw_bits = storage_.unbox_i64(val.bits, pk);
                        return b;
                    }
                }
                b.present = true;
                b.elem_tag = 0x1cu;
                return b;
            }
            b.present = true;
            b.elem_tag = 0x1cu;
            return b;
        };

        std::vector<LinkedEnumParse::Input> inputs;
        inputs.reserve(total);
        if (sig.instance) {
            const auto& recv = frame.stack[first];
            site.nonnull(recv);
            LinkedEnumParse::Input in{};
            in.kind = Kind::Object;
            in.box = pack_box(recv);
            inputs.push_back(std::move(in));
        }
        for (size_t i = 0; i < arity; ++i) {
            const auto& val = frame.stack[first + (sig.instance ? 1u : 0u) + i];
            const Kind pk = sig.parameters[i].kind;
            LinkedEnumParse::Input in{};
            in.kind = pk;
            if (pk == Kind::ByRef || pk == Kind::NativeAddress || pk == Kind::ReferenceAddress) {
                in.is_out = true;
            } else if (pk == Kind::I32) {
                in.bits = static_cast<uint64_t>(val.bits);
            } else if (pk == Kind::I64) {
                in.bits = val.numeric().bits;
            } else if (pk == Kind::String) {
                in.bits = val.kind == Kind::Null ? 0ull : static_cast<uint64_t>(val.bits);
            } else if (pk == Kind::RuntimeType) {
                in.bits = val.kind == Kind::Null ? 0ull : static_cast<uint64_t>(val.bits);
            } else if (pk == Kind::ReadOnlyCharSpan) {
                in.index = val.index;
                in.count = val.count;
                in.span_text = chars_.view(val.bits, val.index, val.count, strings_);
            } else if (pk == Kind::Object) {
                in.box = pack_box(val);
            } else {
                site.error(3, "unsupported linked enum parse operand kind");
            }
            inputs.push_back(std::move(in));
        }

        if (frames_.size() >= depth_ || !remaining_) site.error(7, "linked enum parse depth or fuel limit");
        const auto available = depth_ - static_cast<uint32_t>(frames_.size());

        const auto resource = [&](const Module& source, uint32_t key) {
            return linked_resource_id(source, graph.image(), key, site);
        };
        const auto enum_resolver = [&](uint32_t tok, bool need_names, LinkedEnumParse::EnumMeta& out) -> bool {
            std::vector<uint64_t> values;
            std::vector<std::u16string> names;
            uint8_t tag = 0;
            bool flags = false;
            if (!read_enum_metadata(*dynamic_module_, tok, tag, flags, values, names, need_names))
                return false;
            out.token = tok;
            out.tag = tag;
            out.flags = flags;
            out.values = std::move(values);
            out.name_ids.clear();
            if (need_names) {
                out.name_ids.reserve(names.size());
                for (const auto& nm : names) {
                    auto& id = heap_.enum_names[{tok, nm}];
                    if (!id) id = strings_.create(nm);
                    out.name_ids.push_back(id);
                }
            }
            return true;
        };
        const auto type_name_resolver = [&](uint32_t tok) -> std::u16string {
            const auto& t = dynamic_module_->tables;
            const uint32_t rid = tok & 0xffffffu;
            if ((tok >> 24) != 2u || !rid || rid > t.count(2)) return {};
            std::vector<uint32_t> chain;
            uint32_t cur = rid;
            for (int guard = 0; guard < 16; ++guard) {
                chain.push_back(cur);
                uint32_t enc = 0;
                for (uint32_t i = 1; i <= t.count(41); ++i) {
                    if (t.get(41, i, 0) == cur) { enc = t.get(41, i, 1); break; }
                }
                if (!enc) break;
                cur = enc;
            }
            const auto ns = t.string(t.get(2, chain.back(), 2));
            std::string full = ns.empty() ? std::string(t.string(t.get(2, chain.back(), 1)))
                                          : std::string(ns) + "." + std::string(t.string(t.get(2, chain.back(), 1)));
            for (size_t k = chain.size() - 1; k > 0; --k) {
                full.push_back('+');
                full.append(t.string(t.get(2, chain[k - 1], 1)));
            }
            return std::u16string(full.begin(), full.end());
        };
        const auto has_flags_resolver = [&](uint32_t tok) -> bool {
            return enum_has_flags(*dynamic_module_, tok);
        };

        LinkedEnumParse::Trace trace;
#ifdef NOVACLR_BCL_AUDIT
        trace = [&](const Method& caller, const Instruction& edge, const Method& callee, const char* event) {
            const auto offset = edge.il + (edge.constraint ? 6u : 0u);
            if (!event) {
                priority_trace(caller.type.c_str(), caller.name.c_str(), caller.token, offset, edge.op, edge.operand);
                return;
            }
            const auto* hash = graph.image().sha256.data();
            priority_linked(hash, caller.token, offset, edge.operand, hash, callee.token,
                            callee.type.c_str(), callee.name.c_str(), event);
        };
        const auto leave = [&](bool failed) {
            linked_event(frame, ins, graph.image(), target, failed ? "unwind" : "return");
            priority_trace(target.type.c_str(), target.name.c_str(), frame.function->method->token,
                           ins.il, failed ? 0x20001u : 0x20000u, target.token);
        };
        linked_event(frame, ins, graph.image(), target, "enter");
#endif

        LinkedEnumParse::Output output{};
        try {
            output = graph.execute(inputs, strings_, chars_, heap_.enum_parse_cache,
                                   remaining_, available, trace, resource,
                                   enum_resolver, type_name_resolver, has_flags_resolver);
        } catch (const LinkedEnumParse::Failure& failure) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            auto fault = static_cast<const ir::Error&>(failure);
            fault.caller_image = plan_.image;
            fault.caller_token = frame.function->method->token;
            fault.caller_il = ins.il;
            const auto id = exception_id(fault.reason, site);
            auto& error = exception_types_.at(id - 1);
            error.parameter = failure.parameter;
            error.original = failure.message;
            error.message = exception_text(strings_, fault.reason, error.original, error.parameter);
            if (failure.hresult) error.hresult = failure.hresult;
            throw Raised{fault, id};
        } catch (const ir::Error& error) {
#ifdef NOVACLR_BCL_AUDIT
            leave(true);
#endif
            if (error.image != &graph.image() || error.caller_image) throw;
            throw ir::Error{error.status, error.token, error.il_offset, error.reason, error.image,
                            plan_.image, frame.function->method->token, ins.il};
        }
#ifdef NOVACLR_BCL_AUDIT
        catch (...) {
            leave(true);
            throw;
        }
        leave(false);
#endif

        auto materialize_box = [&](const LinkedEnumParse::BoxData& b) -> Value {
            if (!b.present) return {0, Kind::Object};
            const Kind uk = elem_to_kind(b.elem_tag);
            const uint32_t id = boxable(uk)
                ? storage_.box(interp::signed_bits(static_cast<uint32_t>(b.raw_bits)), uk)
                : storage_.box_i64(b.raw_bits, uk);
            if (b.is_enum) boxed_enums_[id] = b.type_token;
            return {id, Kind::Object};
        };

        auto materialize_array = [&](const LinkedEnumParse::Output& out) -> Value {
            const int32_t len = static_cast<int32_t>(out.array_values.size());
            uint32_t id = 0;
            Kind ak = Kind::Array;
            switch (out.array_elem_tag) {
            case 4u:
                ak = Kind::I8Array;
                id = bytes_.create(len);
                for (int32_t i = 0; i < len; ++i)
                    bytes_.write(id, static_cast<uint32_t>(i), static_cast<uint8_t>(out.array_values[static_cast<size_t>(i)]));
                break;
            case 5u:
                ak = Kind::ByteArray;
                id = bytes_.create(len);
                for (int32_t i = 0; i < len; ++i)
                    bytes_.write(id, static_cast<uint32_t>(i), static_cast<uint8_t>(out.array_values[static_cast<size_t>(i)]));
                break;
            case 6u:
                ak = Kind::I16Array;
                id = chars_.create(len);
                for (int32_t i = 0; i < len; ++i)
                    chars_.write(id, static_cast<uint32_t>(i), static_cast<char16_t>(out.array_values[static_cast<size_t>(i)]));
                break;
            case 7u:
                ak = Kind::U16Array;
                id = chars_.create(len);
                for (int32_t i = 0; i < len; ++i)
                    chars_.write(id, static_cast<uint32_t>(i), static_cast<char16_t>(out.array_values[static_cast<size_t>(i)]));
                break;
            case 8u:
                ak = Kind::Array;
                id = storage_.array(len);
                for (int32_t i = 0; i < len; ++i)
                    storage_.set_element(id, i, interp::signed_bits(static_cast<uint32_t>(out.array_values[static_cast<size_t>(i)])));
                break;
            case 9u:
                ak = Kind::U32Array;
                id = storage_.array(len);
                for (int32_t i = 0; i < len; ++i)
                    storage_.set_element(id, i, interp::signed_bits(static_cast<uint32_t>(out.array_values[static_cast<size_t>(i)])));
                break;
            case 10u:
                ak = Kind::LongArray;
                id = array_views_.create_long(len);
                for (int32_t i = 0; i < len; ++i)
                    array_views_.write_long(id, static_cast<uint32_t>(i), out.array_values[static_cast<size_t>(i)]);
                break;
            case 11u:
                ak = Kind::ULongArray;
                id = array_views_.create_long(len);
                for (int32_t i = 0; i < len; ++i)
                    array_views_.write_long(id, static_cast<uint32_t>(i), out.array_values[static_cast<size_t>(i)]);
                break;
            default:
                site.error(3, "unsupported enum array element tag");
            }
            if (out.array_enum_token != 0) enum_arrays_[{ak, id}] = out.array_enum_token;
            return {id, ak};
        };

        if (output.has_out_scalar) {
            const auto& dest = frame.stack[first + total - 1];
            const Value out_val = graph.storage_tag() >= 10u
                ? Value::from({Kind::I64, output.out_scalar_bits})
                : Value{static_cast<uint32_t>(output.out_scalar_bits), Kind::I32};
            if (dest.kind == Kind::NativeAddress) slot(dest, site) = out_val;
            else write(dest, out_val, site);
        } else if (output.has_out_box && output.has_scalar) {
            write(frame.stack[first + total - 1], materialize_box(output.out_box), site);
        }

        frame.stack.resize(first);
        if (output.has_scalar) {
            if (sig.result.kind == Kind::I64) {
                frame.stack.push_back(Value::from({Kind::I64, output.scalar_bits}));
            } else {
                frame.stack.push_back({static_cast<uint32_t>(output.scalar_bits), Kind::I32});
            }
        } else if (output.has_out_box) {
            frame.stack.push_back(materialize_box(output.out_box));
        } else if (output.has_string) {
            frame.stack.push_back({output.string_id, Kind::String});
        } else if (output.has_string_array) {
            frame.stack.push_back({output.string_array_id, Kind::StringArray});
        } else if (output.has_enum_array) {
            frame.stack.push_back(materialize_array(output));
        } else if (output.has_runtime_type) {
            frame.stack.push_back({output.runtime_type_id, Kind::RuntimeType});
        }
    }
