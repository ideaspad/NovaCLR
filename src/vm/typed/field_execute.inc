    // Included inside Execution. Dispatches FieldInfo metadata, equality,
    // literal constant reads, and live static/instance GetValue/SetValue
    // through original .NET 10.0.14 CoreLib IL.
    static Kind field_scalar_kind(uint8_t tag) {
        switch (tag) {
        case 2: return Kind::Boolean;
        case 3: return Kind::Character;
        case 4: return Kind::I8;
        case 5: return Kind::U8;
        case 6: return Kind::I16;
        case 7: return Kind::U16;
        case 8: return Kind::I32;
        case 9: return Kind::U32;
        case 10: return Kind::I64;
        case 11: return Kind::U64;
        case 12: return Kind::F32;
        case 13: return Kind::F64;
        default: return Kind::Void;
        }
    }

    static uint32_t field_cor_element_of(const Plan& plan, uint32_t tid) {
        if (tid == static_cast<uint32_t>(Kind::Boolean)) return 2u;
        if (tid == static_cast<uint32_t>(Kind::Character)) return 3u;
        if (tid == static_cast<uint32_t>(Kind::I8)) return 4u;
        if (tid == static_cast<uint32_t>(Kind::U8)) return 5u;
        if (tid == static_cast<uint32_t>(Kind::I16)) return 6u;
        if (tid == static_cast<uint32_t>(Kind::U16)) return 7u;
        if (tid == static_cast<uint32_t>(Kind::I32)) return 8u;
        if (tid == static_cast<uint32_t>(Kind::U32)) return 9u;
        if (tid == static_cast<uint32_t>(Kind::I64)) return 10u;
        if (tid == static_cast<uint32_t>(Kind::U64)) return 11u;
        if (tid == static_cast<uint32_t>(Kind::F32)) return 12u;
        if (tid == static_cast<uint32_t>(Kind::F64)) return 13u;
        if (tid == static_cast<uint32_t>(Kind::String)) return 14u;
        if (tid == static_cast<uint32_t>(Kind::Object)) return 28u;
        if (array_identity(tid)) return 0x1du;
        const auto lit = plan.literal_type_names.find(tid);
        if (lit != plan.literal_type_names.end()) {
            if (std::get<1>(lit->second)) {
                const auto u = plan.enum_underlying.find(tid);
                if (u != plan.enum_underlying.end()) return field_cor_element_of(plan, static_cast<uint32_t>(u->second));
                return 8u;
            }
            return std::get<2>(lit->second) ? 0x11u : 0x12u;
        }
        const auto cls = plan.classes.find(tid);
        if (cls != plan.classes.end()) {
            if (plan.enums.count(tid)) return 8u;
            return cls->second.value_type ? 0x11u : 0x12u;
        }
        return 0x12u;
    }

    uint32_t field_normalize_type(uint32_t tid) {
        if ((tid >> 24) == 1u && plan_.classes.count(tid) && !plan_.literal_types.count(tid)) {
            return member_queries_.imported(plan_, tid);
        }
        return tid;
    }

    uint32_t field_parent_type(uint32_t tid, const Plan& plan) {
        tid = field_normalize_type(tid);
        if (!tid || tid == static_cast<uint32_t>(Kind::Object)) return 0;
        if (const auto lit = plan.literal_type_names.find(tid); lit != plan.literal_type_names.end()) {
            if (std::get<1>(lit->second)) return 0x7001u; // System.Enum marker
            return std::get<2>(lit->second) ? static_cast<uint32_t>(Kind::Object) : static_cast<uint32_t>(Kind::Object);
        }
        if (plan.enums.count(tid)) return 0x7001u;
        if (member_query::imported_type(tid)) {
            return field_normalize_type(member_queries_.base(plan, image_queries_.source(*plan.image),
                                        image_queries_.rows(*plan.image), tid));
        }
        if (const auto cls = plan.classes.find(tid); cls != plan.classes.end()) {
            if (cls->second.value_type) return static_cast<uint32_t>(Kind::Object);
            if (cls->second.is_interface) return 0;
            return field_normalize_type(member_queries_.base(plan, image_queries_.source(*plan.image),
                                        image_queries_.rows(*plan.image), tid));
        }
        return static_cast<uint32_t>(Kind::Object);
    }

    bool field_type_is_enum(uint32_t tid) {
        if (plan_.enums.count(tid)) return true;
        const auto lit = plan_.literal_type_names.find(tid);
        if (lit != plan_.literal_type_names.end() && std::get<1>(lit->second)) return true;
        const auto cls = plan_.classes.find(tid);
        if (cls != plan_.classes.end() && (cls->second.base >> 24) == 1) {
            const auto& t = image_queries_.rows(*plan_.image);
            const auto r = cls->second.base & 0xffffffu;
            if (r && r <= t.count(1) && t.string(t.get(1, r, 1)) == "Enum" && t.string(t.get(1, r, 2)) == "System")
                return true;
        }
        return false;
    }

    bool field_type_is_value(uint32_t tid) {
        if (field_type_is_enum(tid)) return true;
        const auto elem = field_cor_element_of(plan_, tid);
        if (elem >= 2 && elem <= 13) return true;
        if (tid == static_cast<uint32_t>(Kind::Decimal) || tid == static_cast<uint32_t>(Kind::DateTime)) return true;
        const auto cls = plan_.classes.find(tid);
        return cls != plan_.classes.end() && cls->second.value_type;
    }

    uint32_t field_enum_underlying_element(uint32_t tid) {
        if (const auto u = plan_.enum_underlying.find(tid); u != plan_.enum_underlying.end()) {
            return field_cor_element_of(plan_, static_cast<uint32_t>(u->second));
        }
        if (tid >> 24 == 2 && plan_.classes.count(tid)) {
            const auto& t = image_queries_.rows(*plan_.image);
            const auto r = tid & 0xffffffu;
            const auto first = t.get(2, r, 4);
            const auto end = r < t.count(2) ? t.get(2, r + 1, 4) : t.count(4) + 1;
            for (auto i = first; i < end; ++i) {
                if ((t.get(4, i, 0) & 0x10u) == 0 && t.string(t.get(4, i, 1)) == "value__") {
                    const auto blob = t.blob(t.get(4, i, 2));
                    if (blob.size >= 2 && plan_.image->bytes[blob.offset] == 6)
                        return plan_.image->bytes[blob.offset + 1];
                }
            }
        }
        return 8u;
    }

    bool field_type_assignable(uint32_t from, uint32_t to) {
        from = field_normalize_type(from);
        to = field_normalize_type(to);
        if (!from || !to) return false;
        if (from == to) return true;
        if (to == static_cast<uint32_t>(Kind::Object)) return true;
        if (!member_query::imported_type(from) && !member_query::imported_type(to)) {
            const auto rel = properties::relation(plan_, properties::Id::AssignableFrom, to, from);
            if (rel >= 0) return rel != 0;
        }
        uint32_t cur = from;
        for (uint32_t depth = 0; depth < 128 && cur; ++depth) {
            if (cur == to) return true;
            const auto next = field_parent_type(cur, plan_);
            if (!next || next == cur || next == 0x7001u) break;
            cur = next;
        }
        return cur == to;
    }

    Value field_live_read(const member_query::Lookup::FieldDescriptor& desc, Value target, Location site) {
        if (!desc.plan_key || !plan_.fields.count(desc.plan_key))
            site.error(5, "unprojected reflected field storage");
        const auto key = desc.plan_key;
        const auto& info = plan_.fields.at(key);
        const auto elem = desc.cor_element;
        const auto enum_tok = desc.enum_type_token;

        const auto box_scalar = [&](uint64_t raw_bits) -> Value {
            const auto scalar_elem = enum_tok ? static_cast<uint8_t>(field_enum_underlying_element(enum_tok)) : elem;
            const auto kind = field_scalar_kind(scalar_elem);
            if (kind == Kind::Void) site.error(5, "unsupported scalar field box");
            const auto id = (kind == Kind::I64 || kind == Kind::U64 || kind == Kind::F32 || kind == Kind::F64)
                ? storage_.box_i64(raw_bits, kind)
                : storage_.box(interp::signed_bits(static_cast<uint32_t>(raw_bits)), kind);
            if (enum_tok) boxed_enums_.emplace(id, enum_tok);
            return {id, Kind::Object};
        };

        if (info.is_static) {
            if (info.owner_instance && plan_.closed_owners.at(info.owner_instance).defining_image)
                initialize_imported(info.owner_instance, site);
            else
                initialize(info.owner, site, info.owner_instance);

            if (info.type.kind == Kind::I32) {
                return box_scalar(static_cast<uint32_t>(static_integer(key, site)));
            }
            if (info.type.kind == Kind::I64 || info.type.kind == Kind::F32 || info.type.kind == Kind::F64) {
                return box_scalar(static_wide_bits(key, site));
            }
            const auto val = read_static_slot(static_slot(key, site).key, info, site);
            return val.bits ? val : Value{0, Kind::Null};
        }

        if (!target.bits || target.kind != Kind::Object) site.error(6, "System.Reflection.TargetException");
        if (info.type.kind == Kind::I32) {
            return box_scalar(storage_.read(target.bits, key));
        }
        if (info.type.kind == Kind::I64 || info.type.kind == Kind::F32 || info.type.kind == Kind::F64) {
            return box_scalar(storage_.read_bits(target.bits, key));
        }
        if (erased_object_field(info)) {
            const auto item = storage_.object_field(target.bits, key);
            return item.bits ? Value{item.bits, item.kind} : Value{0, Kind::Null};
        }
        const auto bits = storage_.read(target.bits, key);
        return bits ? Value{bits, info.type.kind} : Value{0, Kind::Null};
    }

    void field_live_write(const member_query::Lookup::FieldDescriptor& desc, Value target, Value assign, Location site) {
        if (!desc.plan_key || !plan_.fields.count(desc.plan_key))
            site.error(5, "unprojected reflected field storage");
        const auto key = desc.plan_key;
        const auto& info = plan_.fields.at(key);
        const auto elem = desc.cor_element;
        const auto enum_tok = desc.enum_type_token;

        const auto unbox_scalar = [&](Value v, uint64_t& out_bits) {
            if (!v.bits) { out_bits = 0; return; }
            if (v.kind != Kind::Object) site.error(6, "System.ArgumentException");
            const auto tag = storage_.type(v.bits);
            const auto bkind = boxed_kind(tag);
            if (bkind == Kind::Void) site.error(6, "System.ArgumentException");
            if (bkind == Kind::I64 || bkind == Kind::U64 || bkind == Kind::F32 || bkind == Kind::F64) {
                out_bits = storage_.unbox_i64(v.bits, bkind);
            } else {
                out_bits = static_cast<uint32_t>(storage_.unbox(v.bits, bkind));
            }
        };

        if (info.is_static) {
            if (info.owner_instance && plan_.closed_owners.at(info.owner_instance).defining_image)
                initialize_imported(info.owner_instance, site);
            else
                initialize(info.owner, site, info.owner_instance);

            if (info.read_only) {
                const auto* reason = "System.FieldAccessException";
                const auto id = exception_id(reason, site);
                throw Raised{{6, site.token, site.il, reason, site.image}, id};
            }
            if (info.type.kind == Kind::I32) {
                uint64_t raw = 0;
                unbox_scalar(assign, raw);
                Value num = Value::number(static_cast<int32_t>(raw));
                const auto narrow_elem = enum_tok ? static_cast<uint8_t>(field_enum_underlying_element(enum_tok)) : elem;
                if (narrow_elem >= 2 && narrow_elem <= 7) narrow_closed(num, narrow_elem, site);
                static_integer(key, site) = num.integer();
                return;
            }
            if (info.type.kind == Kind::I64 || info.type.kind == Kind::F32 || info.type.kind == Kind::F64) {
                uint64_t raw = 0;
                unbox_scalar(assign, raw);
                static_wide_bits(key, site) = raw;
                return;
            }
            Value ref_val = assign.bits ? assign : Value{0, info.type.kind};
            write_static_slot(static_slot(key, site).key, key, ref_val, site);
            return;
        }

        if (!target.bits || target.kind != Kind::Object) site.error(6, "System.Reflection.TargetException");
        if (info.type.kind == Kind::I32) {
            uint64_t raw = 0;
            unbox_scalar(assign, raw);
            Value num = Value::number(static_cast<int32_t>(raw));
            const auto narrow_elem = enum_tok ? static_cast<uint8_t>(field_enum_underlying_element(enum_tok)) : elem;
            if (narrow_elem >= 2 && narrow_elem <= 7) narrow_closed(num, narrow_elem, site);
            storage_.write(target.bits, key, static_cast<uint32_t>(num.integer()));
            return;
        }
        if (info.type.kind == Kind::I64 || info.type.kind == Kind::F32 || info.type.kind == Kind::F64) {
            uint64_t raw = 0;
            unbox_scalar(assign, raw);
            storage_.write_bits(target.bits, key, raw);
            return;
        }
        if (erased_object_field(info)) {
            storage_.set_object_field(target.bits, key, {assign.bits, assign.bits ? assign.kind : Kind::Null});
            return;
        }
        if (info.type == Type{Kind::Object}) {
            if (assign.bits && assign.kind != Kind::Object && assign.kind != Kind::Array &&
                assign.kind != Kind::ObjectArray && assign.kind != Kind::StringArray &&
                assign.kind != Kind::String)
                site.error(5, "unsupported object field payload");
            if (assign.kind == Kind::String) {
                site.error(5, "erased string payload on non-erased local object field");
            }
            storage_.write(target.bits, key, assign.bits);
            return;
        }
        storage_.write(target.bits, key, assign.bits);
    }

    static double field_value_to_double(const Storage& storage, Value v) {
        if (!v.bits || v.kind != Kind::Object) throw StorageError{6, "System.ArgumentException"};
        const auto kind = boxed_kind(storage.type(v.bits));
        switch (kind) {
        case Kind::Boolean: return storage.unbox(v.bits, kind) ? 1.0 : 0.0;
        case Kind::Character: return static_cast<double>(static_cast<uint16_t>(storage.unbox(v.bits, kind)));
        case Kind::I8: return static_cast<double>(static_cast<int8_t>(storage.unbox(v.bits, kind)));
        case Kind::U8: return static_cast<double>(static_cast<uint8_t>(storage.unbox(v.bits, kind)));
        case Kind::I16: return static_cast<double>(static_cast<int16_t>(storage.unbox(v.bits, kind)));
        case Kind::U16: return static_cast<double>(static_cast<uint16_t>(storage.unbox(v.bits, kind)));
        case Kind::I32: return static_cast<double>(storage.unbox(v.bits, kind));
        case Kind::U32: return static_cast<double>(static_cast<uint32_t>(storage.unbox(v.bits, kind)));
        case Kind::I64: return static_cast<double>(static_cast<int64_t>(storage.unbox_i64(v.bits, kind)));
        case Kind::U64: return static_cast<double>(storage.unbox_i64(v.bits, kind));
        case Kind::F32: {
            uint32_t raw = static_cast<uint32_t>(storage.unbox_i64(v.bits, kind));
            float f = 0;
            std::memcpy(&f, &raw, sizeof(f));
            return static_cast<double>(f);
        }
        case Kind::F64: {
            uint64_t raw = storage.unbox_i64(v.bits, kind);
            double d = 0;
            std::memcpy(&d, &raw, sizeof(d));
            return d;
        }
        default: throw StorageError{6, "System.ArgumentException"};
        }
    }

    static uint64_t field_convert_primitive(const Storage& storage, uint32_t out_tag, Value v) {
        if (!v.bits || v.kind != Kind::Object) throw StorageError{6, "System.ArgumentException"};
        const auto kind = boxed_kind(storage.type(v.bits));
        const bool is_int = kind != Kind::F32 && kind != Kind::F64 && kind != Kind::Void;
        int64_t si = 0;
        uint64_t ui = 0;
        if (is_int) {
            if (kind == Kind::I64) {
                ui = storage.unbox_i64(v.bits, kind);
                si = static_cast<int64_t>(ui);
            } else if (kind == Kind::U64) {
                ui = storage.unbox_i64(v.bits, kind);
                si = static_cast<int64_t>(ui);
            } else {
                const int32_t raw = storage.unbox(v.bits, kind);
                if (kind == Kind::Boolean) { si = raw ? 1 : 0; ui = static_cast<uint64_t>(si); }
                else if (kind == Kind::Character || kind == Kind::U16) { ui = static_cast<uint16_t>(raw); si = static_cast<int64_t>(ui); }
                else if (kind == Kind::U8) { ui = static_cast<uint8_t>(raw); si = static_cast<int64_t>(ui); }
                else if (kind == Kind::U32) { ui = static_cast<uint32_t>(raw); si = static_cast<int64_t>(ui); }
                else if (kind == Kind::I8) { si = static_cast<int8_t>(raw); ui = static_cast<uint64_t>(si); }
                else if (kind == Kind::I16) { si = static_cast<int16_t>(raw); ui = static_cast<uint64_t>(si); }
                else { si = raw; ui = static_cast<uint64_t>(si); }
            }
        }
        const bool unsign = kind == Kind::U8 || kind == Kind::U16 || kind == Kind::Character ||
                            kind == Kind::U32 || kind == Kind::U64 || kind == Kind::Boolean;
        switch (out_tag) {
        case 2: return is_int ? (ui != 0) : (field_value_to_double(storage, v) != 0.0);
        case 3: return static_cast<uint16_t>(is_int ? ui : static_cast<uint64_t>(field_value_to_double(storage, v)));
        case 4: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(si)));
        case 5: return static_cast<uint8_t>(ui);
        case 6: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(si)));
        case 7: return static_cast<uint16_t>(ui);
        case 8: return static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(si)));
        case 9: return static_cast<uint32_t>(ui);
        case 10: return static_cast<uint64_t>(si);
        case 11: return ui;
        case 12: {
            const float f = is_int ? (unsign ? static_cast<float>(ui) : static_cast<float>(si))
                                   : static_cast<float>(field_value_to_double(storage, v));
            uint32_t raw = 0;
            std::memcpy(&raw, &f, sizeof(raw));
            return raw;
        }
        case 13: {
            const double d = is_int ? (unsign ? static_cast<double>(ui) : static_cast<double>(si))
                                    : field_value_to_double(storage, v);
            uint64_t raw = 0;
            std::memcpy(&raw, &d, sizeof(raw));
            return raw;
        }
        default: throw StorageError{6, "System.ArgumentException"};
        }
    }

    std::u16string field_type_display_name(uint32_t tid) {
        for (const auto& part : array_identities) {
            if (tid == static_cast<uint32_t>(part.element_kind)) {
                auto name = part.name.substr(0, part.name.size() - 2);
                return strings_.text(domain_metadata_string(strings_, name));
            }
        }
        if (tid == static_cast<uint32_t>(Kind::String)) return u"System.String";
        if (tid == static_cast<uint32_t>(Kind::Object)) return u"System.Object";
        if (const auto lit = plan_.literal_type_names.find(tid); lit != plan_.literal_type_names.end()) {
            return strings_.text(domain_metadata_string(strings_, std::get<0>(lit->second)));
        }
        if (member_query::imported_type(tid)) {
            const auto num = member_queries_.type_property(tid, properties::Id::FullName, strings_);
            return num.bits ? strings_.text(static_cast<uint32_t>(num.bits)) : u"";
        }
        if (tid >> 24 == 2 && plan_.classes.count(tid)) {
            const auto& t = image_queries_.rows(*plan_.image);
            const auto r = tid & 0xffffffu;
            const auto nm = t.string(t.get(2, r, 1));
            const auto ns = t.string(t.get(2, r, 2));
            const auto full = ns.empty() ? std::string(nm) : std::string(ns) + "." + std::string(nm);
            return strings_.text(domain_metadata_string(strings_, full));
        }
        return u"System.Object";
    }

    void field_call(Frame& frame, const Instruction& ins, const Call& bound, Value receiver,
                    const std::vector<Value>& args, Location site,
                    const FieldInvocation* member_edge = nullptr) {
        const auto* edge = member_edge
            ? member_edge
            : (plan_.dependencies ? plan_.dependencies->field_site(*plan_.image, ins.operand) : nullptr);
        if (!edge || (!member_edge && bound.method != ins.operand) ||
            (ins.op != 0x6f && ins.op != 0x28))
            site.error(3, "invalid reflected field site");
        if (edge->is_static()) {
            if (args.size() != 2) site.error(3, "invalid static field operator site");
        } else {
            site.nonnull(receiver);
            if (receiver.kind != Kind::FieldInfo || args.size() != edge->entry().parameter_count)
                site.error(3, "invalid field reflection receiver");
        }

        const auto& tables = image_queries_.rows(*plan_.image);
        std::map<uint64_t, member_query::Lookup::FieldDescriptor> desc_cache;
        std::map<uint64_t, member_query::Lookup::FieldConstant> const_cache;
        const auto& get_desc = [&](uint64_t fid) -> const member_query::Lookup::FieldDescriptor& {
            auto it = desc_cache.find(fid);
            if (it == desc_cache.end()) {
                it = desc_cache.emplace(fid, member_queries_.field_descriptor(plan_, tables, fid)).first;
            }
            return it->second;
        };
        const auto& get_const = [&](uint64_t fid) -> const member_query::Lookup::FieldConstant& {
            auto it = const_cache.find(fid);
            if (it == const_cache.end()) {
                it = const_cache.emplace(fid, member_queries_.field_constant(plan_, tables, get_desc(fid))).first;
            }
            return it->second;
        };

        using Request = FieldInvocation::Request;
        using Fault = FieldInvocation::Fault;
        const auto read = [&](Request req, uint64_t a, uint64_t b, uint64_t c, void*) -> uint64_t {
            switch (req) {
            case Request::FieldAttributes: return get_desc(a).flags;
            case Request::FieldToken: return get_desc(a).metadata_token;
            case Request::FieldIsLiteral: return get_desc(a).is_literal ? 1u : 0u;
            case Request::FieldName: return domain_metadata_string(strings_, get_desc(a).name);
            case Request::FieldType: return get_desc(a).field_type;
            case Request::FieldDeclaringType: return get_desc(a).declaring_type;
            case Request::FieldReflectedType: return get_desc(a).reflected_type;
            case Request::FieldModule: {
                const auto& d = get_desc(a);
                if (d.is_imported) return imported_module(static_cast<uint32_t>(d.member_id), site).bits;
                return image_query::local_module;
            }
            case Request::FieldSameRef: return a == b ? 1u : 0u;
            case Request::FieldAccessorGet: return member_queries_.field_accessor_state(a);
            case Request::FieldAccessorSet:
                member_queries_.set_field_accessor_state(a, static_cast<uint32_t>(b));
                return 0;
            case Request::ConstantTag: return get_const(a).tag;
            case Request::ConstantBits: return get_const(a).bits;
            case Request::ConstantTextLength: return get_const(a).text.size();
            case Request::ConstantText: return strings_.create(get_const(a).text);
            case Request::EmptyString: return strings_.create(u"");
            case Request::DbNull: return storage_.db_null();
            case Request::LiteralString:
                return strings_.create(*reinterpret_cast<const std::u16string*>(static_cast<uintptr_t>(b)));
            case Request::ResourceString: {
                const auto name = strings_.text(static_cast<uint32_t>(a));
                auto key = std::make_pair(edge->image().sha256, name);
                auto& cache = heap_.linked_resources;
                const auto found = cache.find(key);
                if (found != cache.end()) return found->second;
                if (cache.size() >= 256) site.error(7, "linked resource count limit");
                const auto sid = strings_.create(linked_resource(edge->module(), key.second));
                cache.emplace(std::move(key), sid);
                return sid;
            }
            case Request::FormatMessage1:
            case Request::FormatMessage2:
            case Request::FormatMessage3: {
                std::u16string text = strings_.text(static_cast<uint32_t>(a));
                const auto replace = [&](std::u16string_view marker, uint32_t rep_id) {
                    const auto rep = rep_id ? strings_.text(rep_id) : std::u16string_view{};
                    size_t pos = 0;
                    while ((pos = text.find(marker, pos)) != std::u16string::npos) {
                        text.replace(pos, marker.size(), rep);
                        pos += rep.size();
                    }
                };
                if (req == Request::FormatMessage1) {
                    replace(u"{0}", static_cast<uint32_t>(b));
                } else if (req == Request::FormatMessage2) {
                    replace(u"{0}", static_cast<uint32_t>(b));
                    replace(u"{1}", static_cast<uint32_t>(c));
                } else {
                    replace(u"{2}", static_cast<uint32_t>(b));
                }
                return strings_.create(text);
            }
            case Request::ObjectType: {
                const auto* val = reinterpret_cast<const Value*>(static_cast<uintptr_t>(a));
                if (!val || !val->bits) return 0;
                return field_normalize_type(builtin(Call{{}, {}, 0, Builtin::ObjectGetType}, *val, {}, site).bits);
            }
            case Request::IsInstanceOf: {
                const auto* val = reinterpret_cast<const Value*>(static_cast<uintptr_t>(b));
                if (!val || !val->bits) return 0;
                const auto actual = field_normalize_type(
                    builtin(Call{{}, {}, 0, Builtin::ObjectGetType}, *val, {}, site).bits);
                return field_type_assignable(actual, static_cast<uint32_t>(a)) ? 1u : 0u;
            }
            case Request::TypeElement: {
                const auto tid = static_cast<uint32_t>(a);
                if (field_type_is_enum(tid)) return field_enum_underlying_element(tid);
                return field_cor_element_of(plan_, tid);
            }
            case Request::TypeBase: {
                const auto tid = static_cast<uint32_t>(a);
                if (field_type_is_enum(tid)) {
                    // Return the core Enum TypeDef token so RuntimeType::get_IsActualEnum
                    // sees ParentMethodTable == TypeHandleOf<Enum>()!
                    const auto& t = edge->module().tables;
                    for (uint32_t r = 1; r <= t.count(2); ++r) {
                        if (t.string(t.get(2, r, 1)) == "Enum" && t.string(t.get(2, r, 2)) == "System")
                            return 0x02000000u | r;
                    }
                }
                return field_parent_type(tid, plan_);
            }
            case Request::TypeIsValueType: return field_type_is_value(static_cast<uint32_t>(a)) ? 1u : 0u;
            case Request::TypeIsEnum: return field_type_is_enum(static_cast<uint32_t>(a)) ? 1u : 0u;
            case Request::TypeEnumUnderlying: return field_enum_underlying_element(static_cast<uint32_t>(a));
            case Request::TypeIsAssignableTo:
                return field_type_assignable(static_cast<uint32_t>(a), static_cast<uint32_t>(b)) ? 1u : 0u;
            case Request::TypeName:
                return strings_.create(field_type_display_name(static_cast<uint32_t>(a)));
            case Request::AllocateDefaultValue: {
                const auto tid = static_cast<uint32_t>(a);
                auto* out = reinterpret_cast<Value*>(static_cast<uintptr_t>(b));
                const bool is_enum = field_type_is_enum(tid);
                const auto elem = is_enum ? field_enum_underlying_element(tid) : field_cor_element_of(plan_, tid);
                const auto kind = field_scalar_kind(static_cast<uint8_t>(elem));
                if (kind == Kind::Void) site.error(5, "unsupported reflected default value type");
                const auto id = (kind == Kind::I64 || kind == Kind::U64 || kind == Kind::F32 || kind == Kind::F64)
                    ? storage_.box_i64(0, kind)
                    : storage_.box(0, kind);
                if (is_enum) boxed_enums_.emplace(id, tid);
                *out = {id, Kind::Object};
                return 0;
            }
            case Request::BoxPrimitive: {
                const auto kind = field_scalar_kind(static_cast<uint8_t>(a));
                auto* out = reinterpret_cast<Value*>(static_cast<uintptr_t>(c));
                if (kind == Kind::Void) site.error(5, "unsupported primitive field box");
                const auto id = (kind == Kind::I64 || kind == Kind::U64 || kind == Kind::F32 || kind == Kind::F64)
                    ? storage_.box_i64(b, kind)
                    : storage_.box(interp::signed_bits(static_cast<uint32_t>(b)), kind);
                *out = {id, Kind::Object};
                return 0;
            }
            case Request::BoxEnum: {
                const auto tid = static_cast<uint32_t>(a);
                auto* out = reinterpret_cast<Value*>(static_cast<uintptr_t>(c));
                const auto elem = field_type_is_enum(tid) ? field_enum_underlying_element(tid)
                                                          : field_cor_element_of(plan_, tid);
                const auto kind = field_scalar_kind(static_cast<uint8_t>(elem));
                if (kind == Kind::Void) site.error(5, "unsupported enum field box");
                const auto id = (kind == Kind::I64 || kind == Kind::U64 || kind == Kind::F32 || kind == Kind::F64)
                    ? storage_.box_i64(b, kind)
                    : storage_.box(interp::signed_bits(static_cast<uint32_t>(b)), kind);
                if (field_type_is_enum(tid)) boxed_enums_.emplace(id, tid);
                *out = {id, Kind::Object};
                return 0;
            }
            case Request::ConvertPrimitive: {
                const auto* src = reinterpret_cast<const Value*>(static_cast<uintptr_t>(b));
                auto* out = reinterpret_cast<uint64_t*>(static_cast<uintptr_t>(c));
                *out = field_convert_primitive(storage_, static_cast<uint32_t>(a), *src);
                return 0;
            }
            case Request::LiveGet: {
                const auto& desc = get_desc(a);
                const auto* target = reinterpret_cast<const Value*>(static_cast<uintptr_t>(b));
                auto* out = reinterpret_cast<Value*>(static_cast<uintptr_t>(c));
                *out = field_live_read(desc, *target, site);
                return 0;
            }
            case Request::LiveSet: {
                const auto& desc = get_desc(a);
                const auto* target = reinterpret_cast<const Value*>(static_cast<uintptr_t>(b));
                const auto* assign = reinterpret_cast<const Value*>(static_cast<uintptr_t>(c));
                field_live_write(desc, *target, *assign, site);
                return 0;
            }
            case Request::RaiseException: {
                const auto fault = static_cast<Fault>(a);
                const char* reason =
                    fault == Fault::Target ? "System.Reflection.TargetException" :
                    fault == Fault::Argument ? "System.ArgumentException" :
                    fault == Fault::FieldAccess ? "System.FieldAccessException" :
                    fault == Fault::InvalidOperation ? "System.InvalidOperationException" :
                    fault == Fault::NotSupported ? "System.NotSupportedException" :
                    "System.ArgumentNullException";
                const auto id = exception_id(reason, site);
                auto& err = exception_types_.at(id - 1);
                if (b) {
                    err.original = static_cast<uint32_t>(b);
                    err.message = static_cast<uint32_t>(b);
                    err.arity = 1;
                }
                if (c) err.hresult = static_cast<uint32_t>(c);
                throw Raised{{6, site.token, site.il, reason, site.image}, id};
            }
            default: site.error(3, "invalid field reflection service");
            }
        };

        const auto value = reflection_call(frame, ins, receiver, args, site, edge, read);
        if (bound.signature.result.kind != Kind::Void) frame.stack.push_back(value);
    }
