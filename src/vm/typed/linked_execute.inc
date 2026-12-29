    uint32_t linked_resource_id(const Module& module, const Image& source, uint32_t text, Location site) {
        auto key = std::make_pair(source.sha256, strings_.text(text));
        auto& resources = heap_.linked_resources;
        const auto found = resources.find(key);
        if (found != resources.end()) return found->second;
        if (resources.size() >= 256) site.error(7, "linked resource count limit");
        const auto id = strings_.create(linked_resource(module, key.second));
        resources.emplace(std::move(key), id);
        return id;
    }

    // Custom exceptions retain their TypeDef in the original plan. A linked
    // catch or isinst can see the verified framework base, never that RID.
    bool matches_handler(const Plan& scope, uint32_t token, uint32_t actual, const char* reason) const {
        if (actual && &scope != &plan_) {
            const auto root = plan_.exception_bases.find(actual);
            if (root == plan_.exception_bases.end()) return false;
            return catches(scope, token, plan_.exceptions.at(root->second).c_str());
        }
        return catches(scope, token, actual, reason);
    }

    // Verified foreign methods use this Execution's stack, exception search,
    // cleanup protocol and fuel. No ABI round trip or retry is permitted.
#ifdef NOVACLR_BCL_AUDIT
    void linked_event(const Frame& caller, const Instruction& ins, const Image& image,
                      const Method& method, const char* event, bool origin = false) const {
        const auto* from = caller.function->origin ? caller.function->origin : plan_.image;
        const bool projected = (ins.operand >> 24) == 0xfc ||
            ((ins.operand >> 24) == 0xfd && ins.op == 0x6f && ins.constraint >> 24 == 1) ||
            ((ins.operand >> 24) == 0xe4 && caller.function->origin &&
             (plan_.calls.at(ins.operand).method >> 24) == 10);
        const auto member = !origin && !caller.linked && projected ? plan_.calls.at(ins.operand).method : ins.operand;
        priority_linked(from->sha256.data(), caller.function->method->token, ins.il,
                        origin ? 0u : member, image.sha256.data(), method.token,
                        method.type.c_str(), method.name.c_str(), event);
    }

    void linked_fault(const Frame& frame, const Instruction& ins, const char* event) const {
        if (!frame.linked && !frame.imported_trace) return;
        const auto& fn = *frame.function;
        linked_event(frame, ins, *(fn.origin ? fn.origin : plan_.image), *fn.method, event, true);
    }
#endif

    static Value linked_value(Value value, uint8_t tag) {
        // A Decimal is an immutable pool handle. A managed address also
        // carries its originating frame, slot and access mode.
        // Linked records retain all their fields on a by-value transfer.
        // ValueTuple holds the immutable item-pool index of this execution.
        if (linked_record_arity(tag) || linked_vector_kind(tag) != Kind::Void) return value;
        if (tag == 0x11 || tag == 0x10 || tag == 0x15) return value;
        return Value::from({value.kind, linked_narrow(tag, value.numeric().bits)});
    }

    // Application slots can enter as verified UInt64 outputs or readonly
    // Decimal receivers. The latter may only name the suspended direct caller.
    Value& linked_slot(Value address, Kind element, Location site) {
        const auto kind = element == Kind::Decimal ? Kind::DecimalAddress :
            element == Kind::I64 ? Kind::LinkedU64Address : Kind::LinkedU32SpanAddress;
        if (address.kind != kind || address.bits != 1 || !address.frame ||
            address.field || address.stack_backed || address.count || address.high)
            site.error(3, "invalid linked address");
        for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
            auto& owner = **it;
            if (!owner.linked && element != Kind::I64 && !(element == Kind::Decimal && address.read_only)) break;
            if (owner.id != address.frame) continue;
            const auto index = address.index;
            const auto& locals = owner.function->locals;
            const auto base = owner.variables.size() - locals.size();
            if (index >= owner.variables.size() || owner.variables[index].kind != element)
                site.error(3, "invalid linked address slot");
            if (index < base && !owner.linked) {
                const auto& parameters = owner.function->signature.parameters;
                const size_t first = base - parameters.size();
                if (index < first || parameters[index - first].kind != element)
                    site.error(3, "invalid linked argument slot");
            } else if (owner.linked && index < base && element == Kind::LinkedU32Span) {
                const auto& sig = owner.function->signature;
                if (!address.read_only || index || base != 1 || sig.result != linked_byte_reference ||
                    sig.parameters.size() != 1 || sig.parameters.front() != linked_byte_span)
                    site.error(3, "invalid linked byte argument slot");
                linked_table(owner.variables[index], element, site);
            } else if ((!owner.linked || element != Kind::Decimal) &&
                       (index < base || locals[index - base].kind != element)) {
                site.error(3, "invalid linked address slot");
            }
            return owner.variables[index];
        }
        site.error(3, "expired linked address");
    }

    Value& linked_float_slot(Value address, Kind element, Location site) {
        if (address.kind != Kind::NativeAddress || address.bits != 1 || !address.frame ||
            address.field || address.stack_backed || address.count || address.high ||
            address.list_span || address.sql_present || (element != Kind::F32 && element != Kind::F64))
            site.error(3, "invalid linked floating address");
        auto& cell = slot(address, site);
        if (cell.kind != element) site.error(3, "wrong linked floating slot");
        return cell;
    }

    void linked_float_argument(Value address, Type parameter, bool read_only, Location site) {
        const auto kind = parameter.token == 12 ? Kind::F32 : Kind::F64;
        if (address.kind == Kind::SingleAddress || address.field == wide_element_borrow) {
            const bool single = kind == Kind::F32;
            if (!address.bits || address.frame || address.stack_backed || address.list_span || address.sql_present ||
                address.index >= address.count ||
                (single ? address.kind != Kind::SingleAddress || address.field || address.high ||
                          address.count != static_cast<uint32_t>(storage_.length(address.bits)) :
                          address.kind != Kind::NativeAddress || address.high != 13 ||
                          address.count != array_views_.long_length(address.bits)))
                site.error(3, "invalid linked floating array address");
            return;
        }
        if (!address.field) {
            linked_float_slot(address, kind, site);
            return;
        }
        // Use the caller's checked FieldDef and owning receiver. Never
        // reinterpret a component, span or array element as a field.
        const auto entry = plan_.fields.find(address.field);
        if (address.kind != Kind::NativeAddress || (address.field >> 24) != 4 || !address.bits ||
            address.index || address.frame || address.count || address.high || address.stack_backed ||
            address.list_span || address.sql_present || entry == plan_.fields.end() ||
            entry->second.type != Type{kind} || entry->second.storage_element != parameter.token ||
            (entry->second.read_only && !read_only) || (entry->second.is_static && address.bits != 1))
            site.error(3, "invalid linked floating field");
    }

    DecimalValues::Bits linked_decimal_borrow(Value address, Location site) {
        if (address.kind == Kind::DecimalAddress && address.field == decimal_element_borrow &&
            address.read_only && !address.frame && !address.stack_backed && !address.high && !address.count)
            return decimals_.get(decimal_element(address.bits, address.index, site));
        if (address.kind != Kind::DecimalAddress || !address.bits || address.field >> 24 != 4 ||
            !address.read_only || address.frame || address.index || address.stack_backed ||
            address.high || address.count) site.error(3, "invalid linked Decimal field");
        return storage_.read_decimal(address.bits, address.field);
    }

    Value linked_decimal_source(Value address, Location site) {
        if (!address.field) return linked_slot(address, Kind::Decimal, site);
        return Value::from(decimals_.from_bits(linked_decimal_borrow(address, site)));
    }

    Value& linked_decimal_destination(const Frame& frame, Value address, Location site) {
        // The constructor borrows a source address from its caller. Its
        // private destination is the only writable address in this frame.
        if (address.read_only || address.frame != frame.id || !frame.function->signature.instance ||
            frame.function->signature.result.kind != Kind::Void || address.index != frame.variables.front().index)
            site.error(3, "invalid linked decimal destination");
        return linked_slot(address, Kind::Decimal, site);
    }

    // FieldRVA storage belongs to the verified plan. Values carry a numeric
    // handle local to this execution, independent of a getter's frame.
    std::vector<const LinkedEdge*> linked_tables_;

    Value linked_field_handle(const LinkedEdge& edge, Location site) {
        const auto count = linked_table_count(edge);
        if (!count) site.error(3, "invalid linked field data");
        const auto found = std::find(linked_tables_.begin(), linked_tables_.end(), &edge);
        const auto index = static_cast<size_t>(found - linked_tables_.begin());
        if (index >= UINT32_MAX) site.error(7, "linked field handle limit");
        if (found == linked_tables_.end()) linked_tables_.push_back(&edge);
        return {static_cast<uint32_t>(index + 1), Kind::FieldHandle, 0, 0, true, count};
    }

    const std::vector<uint32_t>& linked_table(Value value, Kind kind, Location site) const {
        if (value.kind != kind || !value.bits || value.bits > linked_tables_.size() || !value.read_only ||
            value.frame || value.field || value.stack_backed || value.high || value.index >= value.count ||
            (kind != Kind::LinkedU32Reference && value.index))
            site.error(3, "invalid linked static storage");
        const auto& table = *linked_tables_[value.bits - 1];
        if (value.count != linked_table_count(table)) site.error(3, "invalid linked static length");
        return table.data;
    }

    const std::u16string& linked_string_data(const Frame& frame, Value address, Location site) {
        if (!frame.linked->string_data_reader() || address.kind != Kind::LinkedU32Reference ||
            !address.read_only || address.frame != frame.id || address.high || address.field ||
            address.stack_backed || !address.bits || address.bits != frame.variables.front().bits ||
            address.index >= address.count)
            site.error(3, "invalid linked string borrow");
        const auto& source = strings_.text(address.bits);
        if (address.count != source.size()) site.error(3, "invalid linked string extent");
        return source;
    }

    void linked_array_range(const Frame& frame, Value array, uint32_t index, uint32_t count, Location site) {
        if (!frame.linked->array_transfer() || frame.variables.size() < 4 ||
            array.kind != Kind::ByteArray || !array.bits || array.frame ||
            array.read_only != frame.linked->stream_writer() || array.bits != frame.variables[1].bits)
            site.error(3, "invalid linked array argument");
        const auto start = frame.variables[2].bits;
        const auto length = frame.variables[3].bits;
        const auto capacity = bytes_.size(array.bits);
        if (start > capacity || length > capacity - start || index < start || index - start > length ||
            count > length - (index - start)) site.error(3, "invalid linked argument range");
    }

    void linked_stream_write(const Frame& frame, Value array, uint32_t index, uint32_t count, Location site) {
        const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
        if (!frame.linked->stream_writer() || !fields.writable || array.kind != Kind::ByteArray ||
            array.frame != frame.id || array.read_only || array.bits != fields.buffer ||
            index < fields.origin || index > fields.length || count > fields.length - index)
            site.error(3, "invalid linked stream destination");
        // WriteByte increments position before stelem.i1. Write changes
        // position only after copying the complete source range.
        if (frame.linked->array_transfer()) {
            const auto size = frame.variables.at(3).bits;
            if (index < fields.position || index - fields.position > size ||
                count > size - (index - fields.position)) site.error(3, "invalid linked write range");
        } else if (count != 1 || index + 1 != fields.position) site.error(3, "invalid linked byte position");
    }

#include "vm/typed/linked_stream_span_execute.inc"
#include "vm/typed/linked_monitor_execute.inc"
#include "vm/typed/linked_stream_factory_execute.inc"
#include "vm/typed/linked_wide_int_execute.inc"

    Kind linked_heap_box(Value value) const {
        if (value.kind != Kind::Object || !value.bits || value.index || value.frame || value.field ||
            value.stack_backed || value.list_span || boxed_enums_.count(value.bits)) return Kind::Void;
        const auto kind = boxed_kind(storage_.type(value.bits));
        for (const auto& type : linked_convertible::types)
            if (type.box == kind) return kind;
        return Kind::Void;
    }

    // The single-Char and Char-array overloads borrow their own argument until
    // TrimHelper returns. conv.u preserves a frame and slot or array handle,
    // never a native VM address.
    Value linked_trim_character(const Frame& frame, Value pointer, Location site) {
        const bool entry = frame.linked->trim_char_entry() || frame.linked->trim_array_entry();
        const auto origin = entry ? frame.id : frame.variables.at(1).frame;
        if (!origin || pointer.frame != origin || pointer.kind != Kind::CharAddress ||
            !pointer.read_only || pointer.field || pointer.high ||
            pointer.stack_backed || pointer.list_span || pointer.sql_present)
            site.error(3, "invalid Trim character borrow");
        if (!pointer.count) {
            if (pointer.bits != 1 || pointer.index != 1)
                site.error(3, "invalid Trim character borrow");
            const auto value = slot(pointer, site);
            if (value.kind != Kind::I32 || value.bits > 0xffffu) site.error(3, "invalid Trim character argument");
            return value;
        }
        for (auto it = frames_.rbegin(); it != frames_.rend(); ++it) {
            const auto& owner = **it;
            if (owner.id != origin) continue;
            if (!owner.linked || !owner.linked->trim_array_entry() || owner.variables.size() < 2)
                site.error(3, "invalid Trim array origin");
            const auto& source = owner.variables[1];
            if (source.kind != Kind::CharArray || !source.read_only || !source.bits ||
                source.bits != pointer.bits || chars_.size(source.bits) != pointer.count ||
                pointer.index >= pointer.count)
                site.error(3, "invalid Trim array borrow extent");
            return {chars_.read(source.bits, pointer.index, &strings_)};
        }
        site.error(3, "expired Trim array borrow");
    }

    void linked_memory(Frame& frame, const Instruction& ins, uint32_t base, Location site, uint32_t& pc) {
        if (ins.op == 0x4e || ins.op == 0x4f || ins.op == 0x56 || ins.op == 0x57) {
            // Preserve aliases and writes before unwind by accessing the
            // same field or array as the local ldind/stind instruction.
            const size_t depth = ins.op >= 0x56 ? 2 : 1;
            if (frame.stack.size() >= depth) {
                const auto& ref = frame.stack[frame.stack.size() - depth];
                const bool element = ref.kind == Kind::SingleAddress ||
                    (ref.kind == Kind::NativeAddress && ref.field == wide_element_borrow && ref.high == 13);
                if ((element || (ref.kind == Kind::NativeAddress && (ref.field >> 24) == 4)) &&
                    !ref.frame && !linked_core_module(*frame.linked->module))
                    return numeric_indirect(frame, ins.op, site);
            }
        }
        if (frame.linked->boxed_receiver()) {
            const auto load = frame.linked->boxed_load();
            if (load && ins.op == 0x02) {
                const auto& self = frame.variables.front();
                const auto kind = frame.linked->boxed_kind();
                if (kind == Kind::Void || linked_heap_box(self) != kind)
                    site.error(3, "invalid boxed value receiver");
                frame.stack.push_back({self.bits, Kind::BoxAddress, static_cast<uint32_t>(kind), 0, true});
                return;
            }
            if (load && ins.op == load) {
                if (!box_memory(frame, ins, site)) site.error(3, "missing linked box address");
                return;
            }
        }
        if ((ins.op == 0x71 || ins.op == 0x81 || ins.op == 0xfe15) && integer_closure(*frame.linked)) {
            const auto pointer = linked_integer_closure_address(frame.linked->arguments);
            return closed_integer_memory(frame, pointer, ins.op, site);
        }
        if (frame.linked->builder_receiver() && (ins.op == 0x8e || ins.op == 0x93 || ins.op == 0x9d)) {
            const bool write = ins.op == 0x9d;
            const auto unit = write ? frame.pop() : Value{};
            const auto offset = ins.op == 0x8e ? Value{} : frame.pop();
            const auto array = frame.pop();
            const auto& self = frame.variables.front();
            if (!array.bits || array.kind != Kind::CharArray || array.frame != frame.id || array.read_only == write ||
                write != frame.linked->builder_writer() || unit.kind != Kind::I32 ||
                array.bits != self.bits || !array.index || array.index > self.index || offset.kind != Kind::I32)
                site.error(3, "invalid builder array scope");
            if (ins.op == 0x8e) {
                if (array.index != self.index) site.error(3, "invalid builder capacity source");
                frame.stack.push_back({array.count});
            } else if (write) {
                builders_.store_chunk_unit(array.bits, array.index, offset.bits, static_cast<char16_t>(unit.bits));
                // Current and its span share the projected array. Preserve
                // in-place stores observed through an already escaped view.
                const auto view = chunk_views_.find({array.bits, array.index});
                if (view != chunk_views_.end() && view->second && offset.bits < chars_.size(view->second))
                    chars_.write(view->second, offset.bits, static_cast<uint16_t>(unit.bits));
            } else {
                const auto units = builders_.chunk(array.bits, array.index);
                if (offset.bits >= units.size()) site.error(6, "System.IndexOutOfRangeException");
                frame.stack.push_back({static_cast<uint32_t>(units[offset.bits])});
            }
            return;
        }
        switch (ins.op) {
        case 0x91: { // ldelem.u1 on the registered read-only range
            if (!frame.linked->stream_receiver() || frame.stack.size() < 2 ||
                !memory_streams_.is_memory_instance(frame.variables.front().bits))
                site.error(3, "invalid linked stream array");
            const auto& array = frame.stack[frame.stack.size() - 2];
            const auto& index = frame.stack.back();
            if (frame.linked->stream_writer()) {
                if (index.kind != Kind::I32) site.error(3, "invalid linked source offset");
                linked_array_range(frame, array, index.bits, 1, site);
                break;
            }
            const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
            if (array.kind != Kind::ByteArray || array.frame != frame.id || !array.read_only ||
                array.bits != fields.buffer || index.kind != Kind::I32 ||
                index.bits < fields.origin || index.bits >= fields.length ||
                (frame.linked->array_reader() && index.bits < fields.position))
                site.error(3, "invalid linked stream window");
            break; // Reuse the ordinary checked byte-array load.
        }
        case 0x9c: { // One destination, selected by the verified transfer direction.
            if (frame.stack.size() < 3 || frame.stack.back().kind != Kind::I32 ||
                frame.stack[frame.stack.size() - 2].kind != Kind::I32)
                site.error(3, "invalid linked byte store");
            const auto array = frame.stack[frame.stack.size() - 3];
            const auto index = frame.stack[frame.stack.size() - 2].bits;
            if (frame.linked->stream_writer()) linked_stream_write(frame, array, index, 1, site);
            else linked_array_range(frame, array, index, 1, site);
            break;
        }
        case 0x8e: {
            if (!frame.linked->arguments.empty() && !frame.linked->list_receiver()) {
                if (frame.stack.empty()) site.error(3, "missing linked vector");
                const auto& value = frame.stack.back();
                if (!linked_vector_type({value.kind}) || value.frame || value.read_only || value.stack_backed ||
                    value.field || value.index || value.count || value.high || value.list_span || value.sql_present)
                    site.error(3, "invalid linked vector length");
                break; // Use the ordinary checked ldlen on the shared array pool.
            }
            const auto array = frame.pop();
            site.nonnull(array);
            if (frame.linked->buffer_validator()) {
                if (array.kind != Kind::ByteArray || !array.read_only || array.bits != frame.variables.front().bits)
                    site.error(3, "invalid linked buffer length");
                frame.stack.push_back({bytes_.size(array.bits)});
                return;
            }
            if (frame.linked->trim_array_entry()) {
                if (array.kind != Kind::CharArray || !array.read_only || array.bits != frame.variables.at(1).bits)
                    site.error(3, "invalid Trim array length");
                frame.stack.push_back({chars_.size(array.bits)});
                return;
            }
            if (array.kind != Kind::LinkedI32Array || array.frame != frame.id || !array.read_only ||
                !frame.linked->list_receiver() || array.bits != frame.variables.front().bits)
                site.error(3, "invalid linked array scope");
            frame.stack.push_back({static_cast<uint32_t>(int_lists_.items(array.bits).size())});
            return;
        }
        case 0x8f: {
            if (!frame.linked->trim_array_entry()) site.error(3, "unsupported linked element address");
            const auto index = frame.pop();
            const auto array = frame.pop();
            site.nonnull(array);
            if (index.kind != Kind::I32 || array.kind != Kind::CharArray || !array.read_only ||
                array.bits != frame.variables.at(1).bits)
                site.error(3, "invalid Trim array element borrow");
            const auto count = chars_.size(array.bits);
            if (index.bits >= count) site.error(6, "System.IndexOutOfRangeException");
            frame.stack.push_back({array.bits, Kind::CharAddress, index.bits, frame.id, true, count});
            return;
        }
        case 0xa5: case 0x75: { // isinst keeps the original reference on success.
            const auto& scope = frame.linked->scope;
            const auto target = scope.types.at(ins.operand);
            if (frame.stack.empty()) site.error(3, "missing linked type test operand");
            auto& value = frame.stack.back();
            if (frame.linked->wide_int_object_argument()) {
                const auto kind = frame.linked->wide_int_kind();
                if (target != Type{kind} || ins.operand != frame.function->owner)
                    site.error(3, "invalid linked wide integer type test");
                const bool boxed = value.bits && value.kind == Kind::Object && storage_.boxed(value.bits, kind);
                if (ins.op == 0xa5) {
                    site.nonnull(value);
                    if (!boxed) site.error(6, "System.InvalidCastException");
                    const auto words = storage_.unbox_wide(value.bits, kind);
                    Value unpacked{words[0], kind};
                    unpacked.high = words[1];
                    unpacked.index = words[2];
                    unpacked.count = words[3];
                    value = unpacked;
                } else if (!boxed) value = {0, Kind::Null};
                return;
            }
            if (frame.linked->time_object_argument()) {
                if (target != Type{frame.linked->time_kind()} || ins.operand != frame.function->owner)
                    site.error(3, "invalid linked time type test");
                const bool boxed = value.bits && instance(value, target);
                if (ins.op == 0xa5) {
                    site.nonnull(value);
                    if (!boxed) site.error(6, "System.InvalidCastException");
                    value = target.kind == Kind::TimeSpan
                        ? Value::from({Kind::TimeSpan, storage_.unbox_i64(value.bits, Kind::TimeSpan)})
                        : Value::from(boxed_dates_.at(value.bits));
                } else if (!boxed) value = {0, Kind::Null};
                return;
            }
            if (frame.linked->rune_object_argument()) {
                if (target != Type{Kind::Rune} || ins.operand != frame.function->owner)
                    site.error(3, "invalid linked Rune type test");
                const bool boxed = value.kind == Kind::Object && value.bits && storage_.boxed(value.bits, Kind::Rune);
                if (ins.op == 0xa5) {
                    site.nonnull(value);
                    if (!boxed) site.error(6, "System.InvalidCastException");
                    value = {static_cast<uint32_t>(storage_.unbox(value.bits, Kind::Rune)), Kind::Rune};
                } else if (!boxed) value = {0, Kind::Null};
                return;
            }
            if (target == Type{Kind::Decimal}) {
                if (!frame.linked->decimal_receiver() || ins.operand != frame.function->owner)
                    site.error(3, "invalid linked Decimal owner");
                const bool boxed = value.kind == Kind::BoxedDecimal && value.bits;
                if (ins.op == 0xa5) {
                    site.nonnull(value);
                    if (!boxed) site.error(6, "System.InvalidCastException");
                    // The box reserves zero for null. The pool's zero Decimal
                    // handle remains valid after unboxing.
                    decimals_.get(value.bits - 1);
                    value = {value.bits - 1, Kind::Decimal};
                } else if (!boxed) value = {0, Kind::Null};
                return;
            }
            if (ins.op == 0xa5) site.error(3, "invalid linked unbox type");
            if (target == Type{Kind::Object} || !value.bits) return;
            if (target != Type{Kind::Exception, ins.operand}) site.error(3, "invalid linked type test");
            if (value.kind == Kind::Exception) {
                const auto& actual = exception_types_.at(value.bits - 1);
                if (matches_handler(scope, ins.operand, actual.type, actual.reason)) return;
            }
            value = {0, Kind::Null};
            return;
        }
        case 0x58: // add a native byte offset to the verified Char* borrow
            if (frame.linked->trim_char_helper() && frame.stack.size() >= 2 &&
                frame.stack[frame.stack.size() - 2].kind == Kind::CharAddress) {
                const auto offset = frame.pop();
                if (offset.kind != (sizeof(void*) == 8 ? Kind::I64 : Kind::I32))
                    site.error(3, "Trim character offset out of range");
                const auto bytes = offset.numeric().bits;
                auto& pointer = frame.stack.back();
                if ((bytes & 1u) != 0) site.error(3, "unaligned Trim character offset");
                if (!pointer.count) {
                    if (bytes) site.error(3, "Trim character offset out of range");
                } else {
                    const auto elem = bytes >> 1;
                    if (elem >= pointer.count || pointer.index >= pointer.count - elem)
                        site.error(3, "Trim character offset out of range");
                    pointer.index += static_cast<uint32_t>(elem);
                }
                linked_trim_character(frame, pointer, site);
                return;
            }
            break;
        case 0xe0: // conv.u on a verified, nonescaping borrow
            if (frame.linked->wide_int_hash_helper() && frame.function->method->name == "GenerateGlobalSeed") {
                if (frame.stack.empty() || frame.stack.back().kind != Kind::ByRef ||
                    frame.stack.back().frame != frame.id || frame.stack.back().read_only)
                    site.error(3, "invalid seed buffer address");
                return;
            }
            if (frame.linked->trim_char_entry() || frame.linked->trim_array_entry()) {
                if (frame.stack.empty()) site.error(3, "missing Trim character address");
                linked_trim_character(frame, frame.stack.back(), site);
                return;
            }
            if (frame.linked->truncation() || frame.linked->sincos_pair()) {
                if (frame.stack.empty() || frame.stack.back().kind != Kind::NativeAddress ||
                    frame.stack.back().frame != frame.id || frame.stack.back().read_only ||
                    (frame.linked->truncation() ? frame.stack.back().index != 0 : frame.stack.back().index == 0))
                    site.error(3, "invalid floating output address");
                return;
            }
            break;
        case 0x0f: case 0xfe0a: { // ldarga
            if (frame.linked->wide_int_hash_combine() && ins.operand < 2) {
                frame.stack.push_back({1, Kind::NativeAddress, ins.operand, frame.id, true});
                return;
            }
            if (frame.linked->wide_int_span() && !ins.operand && frame.function->method->name == "op_Implicit") {
                frame.stack.push_back({1, Kind::LinkedU32SpanAddress, 0, frame.id, true});
                return;
            }
            if (frame.linked->wide_int_div_slow() && ins.operand < frame.variables.size() &&
                frame.variables[ins.operand].kind == Kind::LinkedU32Span) {
                frame.stack.push_back({1, Kind::LinkedU32SpanAddress, ins.operand, frame.id, true});
                return;
            }
            if (frame.linked->wide_int_owner_method() && ins.operand < frame.variables.size() &&
                linked_wide_integer(frame.variables[ins.operand].kind)) {
                frame.stack.push_back({1, Kind::NativeAddress, ins.operand, frame.id, true});
                return;
            }
            if (ins.operand == 1 && frame.linked->trim_char_entry()) {
                frame.stack.push_back({1, Kind::CharAddress, ins.operand, frame.id, true});
                return;
            }
            if (!ins.operand && frame.linked->exponent_argument()) {
                if (frame.variables.at(0).kind != frame.linked->exponent_kind())
                    site.error(3, "invalid exponent argument");
                frame.stack.push_back({1, Kind::NativeAddress, 0, frame.id, true});
                return;
            }
            if (!ins.operand && frame.linked->truncation()) {
                frame.stack.push_back({1, Kind::NativeAddress, 0, frame.id});
                return;
            }
            if (!ins.operand && frame.linked->type_from_handle()) {
                frame.stack.push_back({1, Kind::ReadOnlyObjectAddress, 0, frame.id, true});
                return;
            }
            const auto& sig = frame.function->signature;
            if ((frame.linked->rune_value_source() && !ins.operand) ||
                (frame.linked->rune_instance_compare() && ins.operand == 1) ||
                (frame.linked->rune_writer() && ins.operand == 1)) {
                const bool writer_span = ins.operand && frame.linked->rune_writer();
                const auto kind = writer_span ? frame.linked->rune_span_kind() : Kind::Rune;
                if (frame.variables.at(ins.operand).kind != kind) site.error(3, "invalid Rune value argument");
                const auto address = writer_span ? address_kind(kind) : Kind::RuneAddress;
                frame.stack.push_back({1, address, ins.operand, frame.id, true});
                return;
            }
            if ((frame.linked->utf8_parser() || frame.linked->json_parse_integer() || frame.linked->reader_escape()) &&
                ins.operand == (frame.linked->json_parse_integer() || frame.linked->reader_escape() ? 1u : 0u) &&
                frame.variables.at(ins.operand).kind == Kind::ReadOnlyByteSpan) {
                frame.stack.push_back({1, Kind::ByteSpanAddress, ins.operand, frame.id, true});
                return;
            }
            if (frame.linked->rune_decoder() && !ins.operand &&
                frame.variables.at(0).kind == frame.linked->rune_span_kind()) {
                frame.stack.push_back({1, address_kind(frame.linked->rune_span_kind()), 0, frame.id, true});
                return;
            }
            if (frame.linked->token_argument(ins.operand)) {
                if (frame.variables.at(ins.operand).kind != Kind::CancelToken)
                    site.error(3, "invalid stream cancellation argument");
                frame.stack.push_back({1, Kind::CancelAddress, ins.operand, frame.id, true});
                return;
            }
            if (frame.linked->async_memory() && ins.operand == 1) {
                const auto type = frame.variables.at(1).kind;
                if (type != sig.parameters.at(0).kind) site.error(3, "invalid memory argument type");
                frame.stack.push_back({1, address_kind(type), 1, frame.id, true});
                return;
            }
            if (frame.linked->stream_span_argument() && ins.operand == 1) {
                frame.stack.push_back({1, Kind::ByteSpanAddress, 1, frame.id, true});
                return;
            }
            if (sig.result == linked_byte_reference && !ins.operand) {
                linked_table(frame.variables.at(0), Kind::LinkedU32Span, site);
                frame.stack.push_back({1, Kind::LinkedU32SpanAddress, 0, frame.id, true});
                return;
            }
            if (frame.linked->string_pool_call() && ins.op == 0x0f && !ins.operand) {
                frame.stack.push_back({0, Kind::NativeAddress, 0, frame.id});
                return;
            }
            if (frame.linked->monitor_object_slot(ins.operand) && ins.operand < sig.parameters.size() &&
                sig.parameters[ins.operand] == Type{Kind::Object}) {
                // The owner's argument is the GC root. Zero payload prevents
                // the borrowed slot from looking like a second array root.
                frame.stack.push_back({0, Kind::ReadOnlyObjectAddress, ins.operand, frame.id, true});
                return;
            }
            if (!sig.instance && !ins.operand && frame.linked->comparison_guard()) {
                const bool wide = frame.linked->slots.parameters.front() >= 10;
                if (sig.parameters.front() != Type{wide ? Kind::I64 : Kind::I32})
                    site.error(3, "invalid scalar comparison argument");
                frame.stack.push_back({1, wide ? Kind::NativeAddress : Kind::ByRef, 0, frame.id, true});
                return;
            }
            if (!sig.instance && ins.operand < sig.parameters.size() &&
                sig.parameters[ins.operand] == Type{Kind::I64} && frame.linked->arguments.empty() &&
                !linked_core_module(*frame.linked->module) &&
                linked_wide_address({Kind::NativeAddress, frame.linked->slots.parameters.at(ins.operand)})) {
                if (frame.variables.at(ins.operand).kind != Kind::I64)
                    site.error(3, "invalid linked wide argument");
                frame.stack.push_back({1, Kind::NativeAddress, ins.operand, frame.id});
                return;
            }
            if (!sig.instance && ins.operand < sig.parameters.size() &&
                (sig.parameters[ins.operand] == Type{Kind::F32} || sig.parameters[ins.operand] == Type{Kind::F64}) &&
                frame.linked->slots.parameters.at(ins.operand) ==
                    (sig.parameters[ins.operand].kind == Kind::F32 ? 12 : 13)) {
                frame.stack.push_back({1, Kind::NativeAddress, ins.operand, frame.id});
                return;
            }
            if (!sig.instance && ins.operand < sig.parameters.size() &&
                sig.parameters[ins.operand] == Type{Kind::I32} &&
                frame.linked->slots.parameters.at(ins.operand) == 0x08) {
                frame.stack.push_back({1, Kind::ByRef, ins.operand, frame.id});
                return;
            }
            const auto first = sig.instance ? 1u : 0u;
            if (frame.linked->time_parameter() || frame.linked->time_static() || frame.linked->time_with_kind() ||
                frame.linked->time_comparer() || frame.linked->time_ctor() || frame.linked->time_wrap()) {
                if (ins.operand < first || ins.operand - first >= sig.parameters.size())
                    site.error(3, "invalid linked time slot");
                const auto type = sig.parameters.at(ins.operand - first);
                if (!frame.linked->time_argument(ins.operand, type) || ins.operand >= frame.variables.size() ||
                    frame.variables[ins.operand].kind != type.kind)
                    site.error(3, "invalid linked time argument address");
                if (frame.linked->local_comparer()) {
                    const auto& slot = frame.variables[ins.operand];
                    if (ins.operand != 1 || slot.kind != Kind::Struct ||
                        values_.type(slot.bits) != local_comparer_owner(frame.linked->receiver))
                        site.error(3, "invalid linked value argument address");
                    frame.stack.push_back({slot.bits, Kind::StructAddress, ins.operand, frame.id});
                    return;
                }
                frame.stack.push_back({1, address_kind(type.kind), ins.operand, frame.id, true});
                return;
            }
            if ((first && !frame.linked->decimal_receiver()) || ins.operand < first ||
                ins.operand - first >= sig.parameters.size() ||
                sig.parameters[ins.operand - first].kind != Kind::Decimal)
                site.error(3, "invalid linked argument address");
            frame.stack.push_back({1, Kind::DecimalAddress, ins.operand, frame.id, true});
            return;
        }
        case 0x12: case 0xfe0d: { // ldloca
            const auto& locals = frame.function->locals;
            if (ins.operand >= locals.size()) site.error(3, "invalid linked local address");
            if (frame.linked->wide_int_hash_combine() && (ins.operand == 2 || ins.operand == 3)) {
                frame.stack.push_back({1, Kind::NativeAddress, base + ins.operand, frame.id});
                return;
            }
            if (frame.linked->wide_int_hash_helper() && frame.function->method->name == "GenerateGlobalSeed" &&
                !ins.operand) {
                frame.stack.push_back({1, Kind::ByRef, base, frame.id});
                return;
            }
            if (frame.linked->wide_int_div_slow() &&
                (locals[ins.operand] == linked_wide_int_span || locals[ins.operand] == linked_wide_ro_span)) {
                frame.stack.push_back({1, Kind::LinkedU32SpanAddress, base + ins.operand, frame.id});
                return;
            }
            if (frame.linked->wide_int_owner_method() && linked_wide_integer(locals[ins.operand].kind)) {
                frame.stack.push_back({1, Kind::NativeAddress, base + ins.operand, frame.id});
                return;
            }
            if (frame.linked->reader_escape()) {
                if (ins.operand || base != 2 || locals.front() != Type{Kind::ReadOnlyByteSpan} ||
                    frame.variables.at(base).kind != Kind::ReadOnlyByteSpan || !frame.variables.at(base).read_only)
                    site.error(3, "invalid escaped JSON local");
                frame.stack.push_back({1, Kind::ByteSpanAddress, base, frame.id, true});
                return;
            }
            if (frame.linked->apm_worker()) {
                const auto type = locals[ins.operand];
                if (type == stream_apm_slot::params) {
                    frame.stack.push_back({base + ins.operand + 1, Kind::TaskService,
                                           stream_apm_slot::params_addr.token, frame.id});
                    return;
                }
                if (type == stream_apm_slot::void_result) {
                    frame.stack.push_back({base + ins.operand + 1, Kind::TaskService,
                                           stream_apm_slot::void_addr.token, frame.id});
                    return;
                }
                if (type == Type{Kind::CancelToken}) {
                    frame.stack.push_back({1, Kind::CancelAddress, base + ins.operand, frame.id});
                    return;
                }
                if (type == Type{Kind::TaskAwaiter, 1}) {
                    frame.stack.push_back({1, Kind::TaskAwaiterAddress, base + ins.operand, frame.id});
                    return;
                }
                if (frame.linked->apm_sync() &&
                    ins.operand == (frame.linked->apm_begin() ? 2u : 1u) && type == Type{Kind::I32}) {
                    frame.stack.push_back({1, Kind::ByRef, base + ins.operand, frame.id});
                    return;
                }
                site.error(3, "invalid stream APM local address");
            }
            if (frame.linked->async_memory()) {
                const auto type = locals[ins.operand];
                if ((!ins.operand && type != Type{Kind::ByteSegment}) ||
                    (ins.operand && type != Type{Kind::ValueTaskInt, 1}))
                    site.error(3, "invalid stream memory temporary");
                frame.stack.push_back({1, address_kind(type.kind), base + ins.operand, frame.id});
                return;
            }
            if (frame.linked->current_thread(true)) {
                if (ins.op != 0x12 || ins.operand || base || locals.size() != 1 ||
                    locals.front() != Type{Kind::SyncPrimitive, sync_primitive::ActiveThread} ||
                    frame.variables.size() != 1 || frame.variables.front().kind != Kind::Null)
                    site.error(3, "invalid Thread local");
                frame.stack.push_back({1, Kind::ReferenceAddress, 0, frame.id});
                return;
            }
            if (frame.linked->task_helper() && !ins.operand && locals.size() == 1 &&
                (locals.front() == Type{Kind::CancelToken} || locals.front() == Type{Kind::I32})) {
                const auto kind = locals.front().kind == Kind::I32 ? Kind::ByRef : Kind::CancelAddress;
                frame.stack.push_back({1, kind, base, frame.id});
                return;
            }
            if ((frame.linked->span_transfer() || frame.linked->stream_snapshot()) &&
                locals[ins.operand] == Type{Kind::ByteSpan}) {
                const auto index = base + ins.operand;
                if (frame.linked->stream_writer() || index >= frame.variables.size() ||
                    frame.variables[index].kind != Kind::ByteSpan || !frame.variables[index].read_only)
                    site.error(3, "invalid stream span local");
                frame.stack.push_back({1, Kind::ByteSpanAddress, index, frame.id, true});
                return;
            }
            if (frame.linked->offset_tick_local()) {
                if (ins.operand || base >= frame.variables.size() || frame.variables[base].kind != Kind::I64)
                    site.error(3, "invalid offset tick local");
                frame.stack.push_back({1, Kind::NativeAddress, base, frame.id, true});
                return;
            }
            if (locals[ins.operand] == Type{Kind::DateTime} || locals[ins.operand] == Type{Kind::TimeSpan} ||
                locals[ins.operand] == Type{Kind::TimeOnly} || locals[ins.operand] == Type{Kind::DateTimeOffset}) {
                const auto index = base + ins.operand;
                const auto type = locals[ins.operand];
                if (!frame.linked->time_temporary(index, type) || index >= frame.variables.size() ||
                    frame.variables[index].kind != type.kind) site.error(3, "invalid linked time local");
                frame.stack.push_back({1, address_kind(type.kind), index, frame.id, true});
                return;
            }
            if (locals[ins.operand] == Type{Kind::Decimal}) {
                const auto index = base + ins.operand;
                if ((frame.function->signature.instance && !frame.linked->decimal_receiver()) ||
                    !frame.linked->arguments.empty() ||
                    index >= frame.variables.size() || frame.variables[index].kind != Kind::Decimal)
                    site.error(3, "invalid linked Decimal local");
                // The suspended frame keeps its own copy. Pass only a readonly
                // address until the nested comparison returns.
                frame.stack.push_back({1, Kind::DecimalAddress, index, frame.id, true});
                return;
            }
            if (frame.linked->rune_last_utf8() && ins.operand == 3 && locals[ins.operand] == Type{Kind::Rune}) {
                frame.stack.push_back({1, Kind::RuneAddress, base + ins.operand, frame.id});
                return;
            }
            if (integer_closure(*frame.linked)) {
                const auto pointer = linked_integer_closure_address(frame.linked->arguments);
                const auto index = base + ins.operand;
                const auto kind = pointer.kind == Kind::ByRef ? Kind::I32 : Kind::I64;
                if (index >= frame.variables.size() || frame.variables[index].kind != kind)
                    site.error(3, "invalid linked generic local");
                const auto tag = narrow_integer_reference(pointer) ? pointer.token : 0u;
                frame.stack.push_back({1, pointer.kind, index, frame.id, false, 0, 0, tag});
                return;
            }
            // Ordinary I8/U8 locals use the same checked address as their
            // parameters. CoreLib's private UInt64 output stays distinct.
            if (locals[ins.operand] == Type{Kind::I64} && !frame.function->signature.instance &&
                frame.linked->arguments.empty() && !linked_core_module(*frame.linked->module)) {
                const auto index = base + ins.operand;
                if (frame.variables.at(index).kind != Kind::I64)
                    site.error(3, "invalid linked wide local");
                frame.stack.push_back({1, Kind::NativeAddress, index, frame.id});
                return;
            }
            if (locals[ins.operand] == Type{Kind::F32} || locals[ins.operand] == Type{Kind::F64}) {
                frame.stack.push_back({1, Kind::NativeAddress, base + ins.operand, frame.id});
                return;
            }
            if ((frame.linked->reader_integer() || frame.linked->json_parse_integer()) && !ins.operand) {
                const auto tag = frame.linked->reader_integer() ? frame.linked->reader_integer() :
                    frame.linked->json_parse_integer();
                if (locals.front() != linked_integer_text::local(tag) ||
                    frame.variables.at(base).kind != locals.front().kind)
                    site.error(3, "invalid JSON integer local");
                frame.stack.push_back({1, linked_integer_text::output(tag).kind, base, frame.id});
                return;
            }
            if (locals[ins.operand] == Type{Kind::I32}) {
                frame.stack.push_back({1, Kind::ByRef, base + ins.operand, frame.id});
                return;
            }
            const auto kind = locals[ins.operand].kind;
            if (kind != Kind::I64 && kind != Kind::LinkedU32Span) site.error(3, "invalid linked local type");
            const bool span = kind == Kind::LinkedU32Span;
            frame.stack.push_back({1, span ? Kind::LinkedU32SpanAddress : Kind::LinkedU64Address,
                                   base + ins.operand, frame.id, span});
            return;
        }
        case 0x52: case 0x53: { // stind.i1, stind.i2
            if (ins.op == 0x52 && frame.linked->monitor()) {
                publish_monitor(frame, site);
                return;
            }
            const auto value = frame.pop();
            const auto dest = frame.pop();
            const bool chars = ins.op == 0x53;
            if (value.kind != Kind::I32 || dest.kind != (chars ? Kind::CharAddress : Kind::ByteAddress))
                site.error(3, "invalid Rune element store");
            if (frame.linked->rune_surrogates()) {
                if (!chars || dest.read_only || dest.frame || dest.field || dest.stack_backed ||
                    dest.high || dest.count || dest.list_span || dest.sql_present)
                    site.error(3, "invalid forwarded character");
                const auto same = [&](const Value& out) { return dest.bits == out.bits && dest.index == out.index; };
                if (!same(frame.variables.at(1)) && !same(frame.variables.at(2)))
                    site.error(3, "invalid surrogate destination");
            } else {
                linked_rune_element(frame, dest, site);
            }
            if (chars) chars_.write(dest.bits, dest.index, static_cast<uint16_t>(value.bits));
            else if (dest.stack_backed) blocks_.write(dest.bits, dest.index, 1, value.bits);
            else bytes_.write(dest.bits, dest.index, static_cast<uint8_t>(value.bits));
            return;
        }
        case 0x47: // ldind.u1
            if (frame.linked->reader_scan()) {
                const auto address = frame.pop();
                if (address.kind != Kind::ByteAddress || !address.read_only || address.frame ||
                    address.field || address.stack_backed || address.list_span)
                    site.error(3, "invalid JSON byte reference");
                frame.stack.push_back({bytes_.read(address.bits, address.index)});
                return;
            }
            if (frame.linked->monitor()) {
                const auto flag = frame.pop();
                if (flag.kind != Kind::ByRef || flag.read_only) site.error(3, "invalid Monitor flag");
                frame.stack.push_back({read(flag, site).bits & 0xffu});
                return;
            }
            if (frame.linked->rune_span_kind() == Kind::ReadOnlyByteSpan ||
                (frame.linked->utf8_parser() && !frame.stack.empty() && frame.stack.back().kind == Kind::ByteAddress)) {
                const auto address = frame.pop();
                const auto& span = frame.variables.front();
                if (address.kind != Kind::ByteAddress || !address.read_only || address.frame || address.field ||
                    address.high || address.count || address.list_span || address.sql_present ||
                    address.stack_backed != span.stack_backed || address.bits != span.bits ||
                    address.index < span.index || address.index - span.index >= span.count)
                    site.error(3, "invalid UTF-8 span element");
                const auto byte = span.stack_backed ? static_cast<uint32_t>(blocks_.read(address.bits, address.index, 1))
                                                    : bytes_.read(address.bits, address.index);
                frame.stack.push_back({byte});
                return;
            }
            linked_read_bytes(frame, 1, site);
            return;
        case 0x48: case 0x49: { // ldind.i2 and ldind.u2
            if (frame.function->method->type == "System.Globalization.CharUnicodeInfo") {
                const auto& locals = frame.function->locals;
                if (locals.size() < 2 || locals[1] != (ins.op == 0x48 ? linked_i2_reference : linked_u2_reference))
                    site.error(3, "invalid static word element");
                linked_read_bytes(frame, 2, site, ins.op == 0x48);
                return;
            }
            if (ins.op != 0x49) site.error(3, "invalid signed code unit load");
            const auto address = frame.pop();
            if (frame.linked->rune_span_kind() == Kind::ReadOnlyCharSpan) {
                const auto& span = frame.variables.at(0);
                if (address.kind != Kind::CharAddress || !address.read_only || address.frame || address.field ||
                    address.stack_backed || address.list_span || address.bits != span.bits ||
                    address.index < span.index || address.index - span.index >= span.count)
                    site.error(3, "invalid UTF-16 span element");
                frame.stack.push_back({chars_.read(address.bits, address.index, &strings_)});
                return;
            }
            if (frame.linked->trim_char_helper()) {
                frame.stack.push_back(linked_trim_character(frame, address, site));
                return;
            }
            if (frame.linked->char_receiver()) {
                if (address.kind != Kind::CharAddress || !address.read_only)
                    site.error(3, "invalid linked character borrow");
                frame.stack.push_back({read(address, site).bits & 0xffffu});
                return;
            }
            const auto& source = linked_string_data(frame, address, site);
            frame.stack.push_back({static_cast<uint32_t>(source[address.index])});
            return;
        }
        case 0x4e: case 0x4f: { // ldind.r4, ldind.r8
            const auto address = frame.pop();
            const bool wide = ins.op == 0x4f;
            if (frame.linked->exponent_reader()) {
                const auto value = linked_exponent_source(frame, address, site);
                if (value.kind != (wide ? Kind::F64 : Kind::F32)) site.error(3, "wrong exponent load width");
                frame.stack.push_back(value);
                return;
            }
            if (address.kind == Kind::NativeAddress) {
                frame.stack.push_back(linked_float_slot(address, wide ? Kind::F64 : Kind::F32, site));
                return;
            }
            const auto& data = linked_table(address, Kind::LinkedU32Reference, site);
            const Type handle{Kind::FieldHandle, wide ? 13u : 12u};
            if (linked_tables_[address.bits - 1]->signature.result != handle)
                site.error(3, "wrong floating table type");
            const auto i = size_t{address.index} * (wide ? 2u : 1u);
            const auto upper = wide ? uint64_t{data.at(i + 1)} << 32 : 0;
            frame.stack.push_back(Value::from({wide ? Kind::F64 : Kind::F32, upper | data.at(i)}));
            return;
        }
        case 0x4a: case 0x4b: { // ldind.i4, ldind.u4
            const auto address = frame.pop();
            if (ins.op == 0x4b && address.kind == Kind::LinkedU32Reference && address.stack_backed &&
                frame.linked->wide_int_div_slow()) {
                if (!address.count) site.error(3, "wide span read out of range");
                frame.stack.push_back({static_cast<uint32_t>(blocks_.read(address.bits, address.index, 4))});
                return;
            }
            if (ins.op == 0x4b && address.kind == Kind::LinkedU32Reference) {
                const auto& data = linked_table(address, Kind::LinkedU32Reference, site);
                if (linked_tables_[address.bits - 1]->signature.result != Type{Kind::FieldHandle})
                    site.error(3, "expected UInt32 table");
                frame.stack.push_back({data[address.index]});
                return;
            }
            if (address.kind != Kind::ByRef) site.error(3, "invalid linked I4 load");
            if (address.field && frame.linked->receiver == linked_u4_address) {
                if (ins.op != 0x4b || !address.read_only || !address.frame || (address.field >> 24) != 4)
                    site.error(3, "invalid linked day number borrow");
                const auto date = linked_time_source(slot(address, site), Kind::DateOnly, site);
                frame.stack.push_back(Value::number(date_only_storage(date.numeric().bits)));
                return;
            }
            const auto value = read(address, site);
            if (value.kind != Kind::I32) site.error(3, "invalid linked I4 storage");
            frame.stack.push_back(value);
            return;
        }
        case 0x56: case 0x57: { // stind.r4, stind.r8
            const auto value = frame.pop();
            const auto address = frame.pop();
            const auto kind = ins.op == 0x56 ? Kind::F32 : Kind::F64;
            if (address.read_only || value.kind != kind) site.error(3, "invalid linked floating store");
            linked_float_slot(address, kind, site) = value;
            return;
        }
        case 0x54: { // stind.i4
            const auto value = frame.pop();
            const auto address = frame.pop();
            if (address.kind == Kind::LinkedU32Reference && address.stack_backed &&
                frame.linked->wide_int_div_slow()) {
                if (address.read_only || !address.count || value.kind != Kind::I32)
                    site.error(3, "invalid wide span store");
                blocks_.write(address.bits, address.index, 4, value.bits);
                return;
            }
            if (address.kind != Kind::ByRef || value.kind != Kind::I32)
                site.error(3, "invalid linked I4 store");
            write(address, value, site);
            return;
        }
        case 0x4c: { // ldind.i8
            const auto address = frame.pop();
            if (address.kind != Kind::NativeAddress || !address.frame)
                site.error(3, "invalid linked wide address");
            const auto value = slot(address, site);
            // Both tick fields occupy the whole word. Signedness remains
            // part of the checked receiver and the original comparison IL.
            if (address.field && linked_wide_address(frame.linked->receiver)) {
                if (!address.read_only || (address.field >> 24) != 4)
                    site.error(3, "invalid linked tick borrow");
                const auto kind = frame.linked->receiver.token == 10 ? Kind::TimeSpan : Kind::TimeOnly;
                const auto owner = value.kind == Kind::TimeSpan && kind == Kind::TimeSpan
                    ? value : linked_time_source(value, kind, site);
                frame.stack.push_back(Value::from({Kind::I64, owner.numeric().bits}));
                return;
            }
            if (value.kind != Kind::I64) site.error(3, "invalid linked wide storage");
            frame.stack.push_back(value);
            return;
        }
        case 0x55: { // stind.i8
            const auto value = frame.pop();
            const auto address = frame.pop();
            if (value.kind != Kind::I64 || address.read_only) site.error(3, "invalid linked indirect store");
            if (address.kind == Kind::NativeAddress && address.frame) {
                auto& cell = slot(address, site);
                if (cell.kind != Kind::I64) site.error(3, "invalid linked wide storage");
                cell = value;
            } else if (address.kind == Kind::LinkedU64Address && unsigned_element(address)) {
                array_views_.write_long(address.bits, address.index, value.numeric().bits);
            } else linked_slot(address, Kind::I64, site) = value;
            return;
        }
        case 0x10: case 0xfe0b: // starg
            if (frame.linked->rune_last_utf8()) {
                const auto next = frame.pop();
                if (ins.operand || !linked_utf8_suffix(frame, next)) site.error(3, "invalid UTF-8 suffix store");
                frame.variables.front() = next;
                return;
            }
            if (frame.function->signature.instance ?
                frame.function->signature.result.kind != Kind::Void ||
                frame.function->signature.parameters.size() != 1 || ins.operand != 1 :
                frame.linked->slots.parameters.at(ins.operand) == 0x10)
                site.error(3, "invalid linked argument store");
            break;
        case 0x71: case 0x81: case 0x7b: case 0x7d: case 0xd0:
            site.error(3, "missing linked value edge");
        default: break;
        }
        non_call(frame, ins, base, site, pc);
    }

    struct LinkedActivation {
        Frame frame;
        Frame* parent;
        const Instruction* instruction;
        uint32_t pc = 0;
    };

#ifdef NOVACLR_BCL_AUDIT
    void linked_record(const LinkedActivation& active, const char* event, uint32_t status) const {
        const auto& parent = *active.parent;
        const auto& ins = *active.instruction;
        const auto& fn = *active.frame.function;
        linked_event(parent, ins, *fn.origin, *fn.method, event);
        if (!parent.linked && status)
            priority_trace(fn.method->type.c_str(), fn.method->name.c_str(),
                           parent.function->method->token, ins.il, status, fn.method->token);
    }

    // The first pass can call back into the source assembly before an
    // exception leaves its throwing frame. Keep that root separate in traces.
    struct SearchTrace {
        const Execution& execution;
        const Frame* frame;
        const ir::Error* sequence;
        explicit SearchTrace(const Execution& owner)
            : execution(owner), frame(owner.frames_.empty() ? nullptr : owner.frames_.back()),
              sequence(owner.sequence_fault_) {
            record("suspend");
            execution.sequence_fault_ = nullptr;
        }
        ~SearchTrace() {
            execution.sequence_fault_ = sequence;
            record("resume");
        }
        void record(const char* event) const {
            if (sequence) {
                const auto& image = *sequence->image;
                const auto& method = image.methods.at((sequence->token & 0xffffffu) - 1);
                priority_linked(image.sha256.data(), method.token, sequence->il_offset, 0,
                                image.sha256.data(), method.token, method.type.c_str(),
                                method.name.c_str(), event);
                return;
            }
            if (frame && (frame->linked || frame->imported_trace))
                execution.linked_fault(*frame, frame->function->code.at(frame->index), event);
        }
    };
#endif

#include "vm/typed/linked_string_pool_execute.inc"

    static bool linked_public_value(Kind kind) {
        return kind == Kind::I32 || kind == Kind::I64 || kind == Kind::F32 ||
               kind == Kind::F64 || kind == Kind::Decimal;
    }

    // Only a verified System.Exception signature can transport this
    // invocation's exception handle. Normalize ldnull in either direction.
    Value linked_exception_value(const Value& value, uint8_t tag, Location site) const {
        if (tag != 0x12 || (value.kind != Kind::Exception && !(value.kind == Kind::Null && !value.bits)) ||
            value.bits > exception_types_.size() || value.frame || value.field || value.stack_backed)
            site.error(3, "invalid linked exception value");
        return {value.bits, Kind::Exception};
    }

    void check_linked_tuple(const Value& value, uint8_t tag, Location site) const {
        const auto shape = metadata::record_shape::is_tuple(tag) ? tag : 0u;
        // A tuple is a value, never a borrow into a suspended frame.
        if (value.bits > value_tuples_.size() || value.frame || value.field || value.stack_backed ||
            value.high || value.index != shape || value.count || value.read_only || value.list_span)
            site.error(3, "invalid linked tuple value");
    }

    Value linked_dispatch(Value value, Location site) const {
        if ((value.kind != Kind::ExceptionDispatch && !(value.kind == Kind::Null && !value.bits)) ||
            value.bits > exception_dispatch_.size() || value.frame || value.field || value.stack_backed)
            site.error(3, "invalid linked exception dispatch handle");
        return {value.bits, Kind::ExceptionDispatch};
    }

    static void check_linked_pair(const Value& value, uint8_t tag, Location site) {
        if (value.frame || value.field || value.stack_backed || value.read_only || value.list_span ||
            (value.index && metadata::record_shape::pair_element(tag, 0) != metadata::record_shape::i8) ||
            (value.count && metadata::record_shape::pair_element(tag, 1) != metadata::record_shape::i8))
            site.error(3, "invalid linked pair value");
    }

    void linked_argument(Value value, Kind kind, uint8_t tag, Location site) {
        if (value.kind != kind || (linked_tuple_arity(tag) != 0) != (kind == Kind::ValueTuple) ||
            metadata::record_shape::is_pair(tag) != (kind == Kind::IntPair) ||
            (tag == 0x11) != (kind == Kind::Decimal || linked_wrapped_float(kind) || linked_wide_integer(kind)))
            site.error(3, "invalid linked argument");
        // All four words belong to the numeric value. It cannot borrow storage.
        if (linked_wide_integer(kind) && (value.frame || value.field || value.read_only ||
            value.stack_backed || value.list_span || value.sql_present))
            site.error(3, "invalid linked wide value");
        if (kind == Kind::ValueTuple) check_linked_tuple(value, tag, site);
        if (kind == Kind::IntPair) check_linked_pair(value, tag, site);
        if (kind == Kind::DecimalAddress || kind == Kind::LinkedU64Address ||
            kind == Kind::LinkedU32SpanAddress) {
            if (tag != 0x10 || value.read_only != (kind != Kind::LinkedU64Address))
                site.error(3, "invalid linked byref access");
            const auto element = kind == Kind::DecimalAddress ? Kind::Decimal :
                kind == Kind::LinkedU64Address ? Kind::I64 : Kind::LinkedU32Span;
            if (kind == Kind::DecimalAddress && value.field)
                linked_decimal_borrow(value, site);
            else if (kind != Kind::LinkedU64Address || !unsigned_element(value))
                linked_slot(value, element, site);
        } else if (tag == 0x10 || tag == 0x15 || kind == Kind::LinkedU32Reference ||
                   kind == Kind::LinkedU32Span || kind == Kind::FieldHandle) {
            site.error(3, "invalid linked internal argument");
        }
    }

    // Resolve the receiver on demand while its caller is suspended. Only an
    // offset and a checked view cross the frame boundary, never a native pointer.
    Value borrowed_span(const LinkedFunction& target, Value receiver, Location site) {
        const bool input = receiver.field == static_cast<uint32_t>(LinkedField::JsonBuffer) &&
            target.borrow->view == Type{Kind::ReadOnlyByteSpan};
        const bool span_field = !receiver.frame && receiver.bits && !receiver.index &&
            (receiver.field >> 24) == 4 && plan_.fields.count(receiver.field) &&
            !plan_.fields.at(receiver.field).is_static && value_field(receiver.field) &&
            plan_.fields.at(receiver.field).type == target.borrow->view &&
            is_ref_struct_span(target.borrow->view.kind);
        if (receiver.kind != Kind::LinkedU32SpanAddress || !receiver.read_only || receiver.count ||
            receiver.high || receiver.stack_backed ||
            (!span_field && (!receiver.frame || receiver.bits != 1 || (receiver.field && !input))))
            site.error(3, "invalid linked span borrow");
        auto view = input ? json_scan_buffer(receiver, site) : slot(receiver, site);
        const auto kind = target.borrow->view.kind;
        // The object view produced by CastUp<string> keeps its StringPool
        // identity through Unsafe.Add and the eventual ldind.ref.
        const bool covariant = kind == Kind::ReadOnlyObjectSpan && view.bits && view.high == 1;
        const bool numeric = numeric_span_kind(kind);
        const bool named = value_span_kind(kind);
        if (view.frame) {
            if (view.kind != kind || view.bits || view.field || view.stack_backed || view.list_span ||
                view.count > 1 || view.high != (numeric ? target.borrow->view.token : 0u))
                site.error(3, "invalid linked frame span source");
            if (target.borrowed_span_item() && target.borrow->writable() && view.read_only)
                site.error(3, "readonly linked span storage");
            view.read_only = true;
            return view;
        }
        if (view.kind != kind || view.frame || view.field ||
            (view.high && !covariant && !numeric && !named && kind != Kind::PauseView) ||
            (view.stack_backed && kind != Kind::ReadOnlySpan && kind != Kind::ReadOnlyByteSpan &&
             kind != Kind::Span && kind != Kind::ByteSpan && !numeric))
            site.error(3, "invalid linked span source");
        if (named || kind == Kind::RangeSpan) {
            const auto type = target.borrow->view;
            if (view.list_span || (view.high != type.token && (view.high || view.bits || view.index || view.count)) ||
                uint64_t{view.index} + view.count > span_array_length(type, view.bits, site))
                site.error(3, "invalid span value extent");
        }
        if (numeric) {
            const auto tag = target.borrow->view.token;
            if (view.list_span || numeric_span_array(tag) == Kind::Void ||
                (view.high != tag && (view.high || view.bits || view.index || view.count)))
                site.error(3, "invalid linked numeric element");
            const auto extent = view.stack_backed ? blocks_.size(view.bits) :
                                numeric_span_length(tag, view.bits, site);
            if (view.index + uint64_t{view.count} * span_stride(view) > extent)
                site.error(3, "invalid linked numeric extent");
        }
        if (target.borrowed_span_item() && target.borrow->writable() && view.read_only)
            site.error(3, "readonly linked span storage");
        if (report_view(kind)) {
            if (view.list_span) site.error(3, "invalid snapshot owner");
            report_length(view, site);
        }
        view.read_only = true;
        return view;
    }

    // A single caller-owned element supplies at most one element of backing
    // storage. The constructor IL supplies the length stored in the result.
    Value linked_element_reference(const LinkedSpanBorrow& borrow, Value address, Location site) {
        if (address.frame) {
            const auto expected = borrow.element_address();
            const bool byte_slot = borrow.tag == 5 && address.kind == Kind::ByRef;
            if ((address.kind != expected.kind && !byte_slot) || address.field || address.stack_backed ||
                (address.read_only && borrow.writable()))
                site.error(5, "unsupported frame span element address");
            const auto& cell = slot(address, site);
            if (borrow.tag == 28) {
                if (cell.kind != Kind::Object && cell.kind != Kind::String && cell.kind != Kind::Array &&
                    cell.kind != Kind::ObjectArray && cell.kind != Kind::StringArray &&
                    cell.kind != Kind::Delegate && cell.kind != Kind::Exception &&
                    cell.kind != Kind::BoxedStruct && cell.kind != Kind::Null)
                    site.error(5, "incompatible object frame span element storage");
            } else {
                const Kind cell_kind = borrow.tag == 10 || borrow.tag == 11 ? Kind::I64 :
                                       borrow.tag == 12 ? Kind::F32 :
                                       borrow.tag == 13 ? Kind::F64 :
                                       borrow.tag == 14 ? Kind::String : Kind::I32;
                if (cell.kind != cell_kind && !(cell.kind == Kind::Null && borrow.tag == 14))
                    site.error(5, "incompatible frame span element storage");
            }
            Value result{0, Kind::LinkedU32Reference, address.index, address.frame, true, 1};
            if (numeric_span_kind(borrow.view.kind)) result.high = borrow.tag;
            return result;
        }
        if (borrow.tag == 14 && (address.kind == Kind::ReadOnlyStringAddress ||
                                 (address.kind == Kind::StructReferenceAddress && !address.field && address.high == 0x0eu))) {
            if (!address.bits || address.index >= static_cast<uint32_t>(strings_.array_length(address.bits)))
                site.error(5, "invalid string span element");
            return {address.bits, Kind::LinkedU32Reference, address.index, 0, true, 1};
        }
        if (borrow.tag == 28 && (address.kind == Kind::ReadOnlyObjectAddress ||
                                 (address.kind == Kind::StructReferenceAddress && !address.field && !address.high))) {
            if (!address.bits) site.error(5, "invalid object span element");
            const auto limit = address.high ? static_cast<uint32_t>(strings_.array_length(address.bits))
                                            : static_cast<uint32_t>(storage_.length(address.bits));
            if (address.index >= limit) site.error(5, "invalid object span element");
            return {address.bits, Kind::LinkedU32Reference, address.index, 0, true, 1, 0, address.high};
        }
        if (borrow.tag == 12 && address.kind == Kind::SingleAddress) {
            if (address.field || !address.bits || (address.read_only && borrow.writable()) ||
                address.index >= static_cast<uint32_t>(storage_.length(address.bits)))
                site.error(5, "invalid Single span element");
            return {address.bits, Kind::LinkedU32Reference, address.index, 0, true, 1};
        }
        if ((borrow.tag == 10 || borrow.tag == 11 || borrow.tag == 13) && address.kind == Kind::NativeAddress) {
            if ((address.field && address.field != wide_element_borrow) || !address.bits ||
                (address.read_only && borrow.writable()))
                site.error(5, "invalid wide span element");
            const auto limit = address.stack_backed ? blocks_.size(address.bits) : array_views_.long_length(address.bits);
            if (address.index >= limit) site.error(5, "wide span exceeds live backing storage");
            Value result{address.bits, Kind::LinkedU32Reference, address.index, 0, true, 1, 0, borrow.tag};
            result.stack_backed = address.stack_backed;
            return result;
        }
        if (borrow.tag == 3 && address.kind == Kind::CharAddress) {
            if (address.field || !address.bits || (address.read_only && borrow.writable()) ||
                address.index >= chars_.size(address.bits))
                site.error(5, "invalid Char span element");
            return {address.bits, Kind::LinkedU32Reference, address.index, 0, true, 1};
        }
        if (address.kind != borrow.element_address().kind || address.frame || address.field || !address.bits ||
            address.high || (address.read_only && borrow.writable()))
            site.error(5, "unsupported span element address");
        if (address.kind == Kind::ByteAddress) {
            const auto size = address.stack_backed ? blocks_.size(address.bits) : bytes_.size(address.bits);
            if (address.index >= size) site.error(5, "byte span exceeds live backing storage");
        } else if (address.stack_backed || (address.index == boxed_payload ? !storage_.boxed(address.bits) :
                   address.index >= static_cast<uint32_t>(storage_.length(address.bits)))) {
            site.error(5, "invalid managed span element");
        }
        // Retain the storage ID, offset and domain. No native pointer crosses
        // the call boundary, including for StrongBox payloads and stack blocks.
        address.kind = Kind::LinkedU32Reference;
        address.read_only = true;
        address.count = 1;
        return address;
    }

    // The constructor's extra slot is private until its two verified stores
    // complete. This slot is outside the ordinary argument/local namespace.
    static Value& linked_span_destination(Frame& frame, Value address, Location site) {
        if (!frame.linked || !frame.linked->borrowed_span_ctor() ||
            frame.variables.size() != frame.linked->slots.parameters.size() + 2 ||
            address.kind != Kind::LinkedU32SpanAddress || address.bits != 1 ||
            address.index != frame.variables.size() - 1 ||
            address.frame != frame.id || address.read_only || address.field || address.high || address.count ||
            address.stack_backed || address.list_span)
            site.error(3, "invalid linked span destination");
        return frame.variables.back();
    }

    // Borrow only elements within the original slice. A later call into
    // UnicodeUtility may receive individual addresses, never the entire array.
    static void linked_rune_element(const Frame& frame, Value dest, Location site) {
        if (!frame.linked || !frame.linked->rune_writer()) site.error(3, "missing Rune writer");
        const auto& span = frame.variables.at(1);
        if (span.kind != frame.linked->rune_span_kind() || span.read_only || dest.read_only ||
            dest.kind != (span.kind == Kind::CharSpan ? Kind::CharAddress : Kind::ByteAddress) ||
            dest.frame || dest.field || dest.high || dest.count || dest.list_span || dest.sql_present ||
            dest.stack_backed != span.stack_backed || dest.bits != span.bits ||
            dest.index < span.index || dest.index - span.index >= span.count)
            site.error(3, "invalid Rune destination element");
    }

    static bool linked_utf8_suffix(const Frame& frame, Value suffix) {
        const auto& source = frame.variables.front();
        return frame.linked && frame.linked->rune_last_utf8() && source.kind == Kind::ReadOnlyByteSpan &&
               source.read_only && suffix.kind == source.kind && suffix.read_only && !suffix.field && !suffix.frame &&
               !suffix.high && !suffix.list_span && !suffix.sql_present && source.bits == suffix.bits &&
               source.stack_backed == suffix.stack_backed && suffix.index >= source.index &&
               uint64_t{suffix.index} + suffix.count == uint64_t{source.index} + source.count;
    }

    static bool linked_rune_value(Value value) {
        return value.kind == Kind::Rune && !value.high && !value.frame && !value.index &&
               !value.count && !value.field && !value.read_only && !value.stack_backed &&
               !value.list_span && !value.sql_present;
    }

    static bool linked_rune_address(Value address, bool readonly = false) {
        return address.kind == Kind::RuneAddress && address.bits == 1 && address.frame &&
               !address.field && !address.high && !address.count && address.read_only == readonly &&
               !address.stack_backed && !address.list_span && !address.sql_present;
    }

    // DecodeLastFromUtf8 lends DecodeFromUtf8 either both original outputs
    // or both private locals. A mixed pair must not publish tentative data.
    static void linked_utf8_outputs(const Frame& parent, const std::vector<Value>& args, Location site) {
        const auto& rune = args.at(1);
        const auto& count = args.at(2);
        if (!linked_rune_address(rune) || count.kind != Kind::ByRef || count.read_only)
            site.error(3, "invalid UTF-8 decoder outputs");
        if (rune.frame == parent.id) {
            const auto base = parent.function->signature.parameters.size();
            if (rune.index != base + 3 || count.index != base + 4 || count.frame != parent.id || count.bits != 1 ||
                count.field || count.high || count.count || count.stack_backed || count.list_span || count.sql_present ||
                !linked_rune_value(parent.variables.at(rune.index)) || parent.variables.at(count.index).kind != Kind::I32)
                site.error(3, "invalid UTF-8 decoder temporaries");
        } else {
            const auto& out = parent.variables.at(2);
            if (count.frame != out.frame || count.field != out.field || count.index != out.index ||
                count.bits != out.bits || count.high != out.high || count.stack_backed != out.stack_backed ||
                count.count != out.count || count.list_span != out.list_span || count.sql_present != out.sql_present)
                site.error(3, "invalid forwarded UTF-8 count");
        }
    }

    static Value& linked_rune_destination(Frame& frame, Value address, Location site) {
        if (!frame.linked || !frame.linked->rune_ctor() ||
            frame.variables.size() != frame.linked->slots.parameters.size() + 2 + frame.function->locals.size() ||
            !linked_rune_address(address) || address.frame != frame.id ||
            address.index != frame.linked->slots.parameters.size() + 1)
            site.error(3, "invalid linked Rune constructor destination");
        return frame.variables.at(address.index);
    }

    // A decoder also has an Int32 out slot. Only the verified Rune out
    // parameter may be forwarded to TryCreate or used by stobj / initobj.
    Value& linked_rune_output(Frame& frame, Value address, Location site) {
        if (!linked_rune_address(address)) site.error(3, "invalid linked Rune address");
        if (frame.linked) {
            const auto& slots = frame.linked->slots;
            const auto& parameters = frame.function->signature.parameters;
            if (parameters.empty()) site.error(3, "missing linked Rune output");
            const auto index = frame.linked->rune_decoder() ? 1u : parameters.size() - 1;
            if (index >= parameters.size() || index >= 3 || frame.function->signature.instance ||
                parameters[index] != Type{Kind::RuneAddress} || !(slots.out_parameters & (uint32_t{1} << index)))
                site.error(3, "invalid linked Rune output");
            const auto& out = frame.variables.at(index);
            if (!linked_rune_address(out) || address.frame != out.frame || address.index != out.index)
                site.error(3, "invalid forwarded Rune output");
        } else if (address.frame != frame.id) site.error(3, "invalid Rune output frame");
        auto& value = slot(address, site);
        if (!linked_rune_value(value)) site.error(3, "invalid Rune output slot");
        return value;
    }

    // Check storage provenance at the return boundary. A span backed by a
    // stack block uses byte offsets. A boxed cell has a distinct empty suffix.
    Value linked_slice_result(Frame& frame, Value result, Location site) {
        const auto receiver = frame.variables.front();
        const auto source = borrowed_span(*frame.linked, receiver, site);
        const bool words = source.kind == Kind::Span || source.kind == Kind::ReadOnlySpan;
        const bool boxed_end = !source.stack_backed && words && source.index == boxed_payload &&
                               result.index == boxed_payload - 1 && !result.count;
        const auto stride = span_stride(source);
        const auto delta = boxed_end ? 1u : result.index - source.index;
        if (result.kind != Kind::LinkedU32Span || !result.read_only || result.frame != source.frame || result.field ||
            source.bits != result.bits || source.high != result.high || source.stack_backed != result.stack_backed ||
            source.list_span != result.list_span || (!boxed_end && result.index < source.index) ||
            delta % stride || delta / stride > source.count || result.count > source.count - delta / stride)
            site.error(3, "invalid linked slice result");
        result.kind = source.kind;
        result.read_only = slot(receiver, site).read_only;
        return result;
    }

    // Reads may borrow an initialized caller slot, a projected readonly static
    // field or an existing duration element. No writable alias escapes.
    Value linked_time_source(Value address, Kind expected, Location site) {
        const bool duration = expected == Kind::TimeSpan;
        if (!address.read_only || address.field || address.stack_backed || address.list_span)
            site.error(3, "invalid linked time borrow");
        Value value;
        if (duration && address.kind == Kind::PauseItem) {
            value = memory_element(address);
        } else if (duration && address.kind == Kind::SpanElementAddress) {
            value = span_element(address, {Kind::TimeSpan}, site);
        } else {
            if (address.kind != address_kind(expected) ||
                address.high || address.count) site.error(3, "invalid linked time receiver");
            if (address.index == UINT32_MAX) {
                if (!duration && expected != Kind::DateTime && expected != Kind::DateTimeOffset)
                    site.error(3, "invalid projected time constant");
                const auto entry = plan_.calls.find(address.bits);
                if (address.frame || entry == plan_.calls.end() ||
                    entry->second.builtin != (duration ? Builtin::TimeField : Builtin::DateField))
                    site.error(3, "invalid linked time constant");
                value = Value::from(duration ? interval_field(entry->second) : date_field(entry->second));
            } else {
                value = slot(address, site);
            }
        }
        if (value.kind != expected) site.error(3, "invalid linked time storage");
        return value;
    }

    // The two stobj instructions in DateTime.Deconstruct must write the
    // original, still-live caller slots. Neither output can alias this.
    Value& linked_date_output(Frame& frame, Value address, Kind expected, Location site) {
        if ((expected != Kind::DateOnly && expected != Kind::TimeOnly) || address.kind != address_kind(expected) ||
            address.bits != 1 || !address.frame || address.read_only || address.field || address.high ||
            address.count || address.stack_backed || address.list_span || address.sql_present)
            site.error(3, "invalid date component borrow");
        if (frame.linked) {
            if (!frame.linked->date_pair()) site.error(3, "invalid date component owner");
            const auto& out = frame.variables.at(expected == Kind::DateOnly ? 1 : 2);
            if (out.kind != address.kind || out.frame != address.frame || out.index != address.index ||
                out.read_only || out.frame == frame.id)
                site.error(3, "invalid date component destination");
        } else if (address.frame != frame.id) site.error(3, "invalid date component frame");
        auto& output = slot(address, site);
        if (output.kind != expected) site.error(3, "invalid date component slot");
        return output;
    }

    Value& linked_record_destination(Frame& frame, Value address, Location site) {
        const auto index = frame.function->signature.parameters.size() + 1;
        if (!frame.linked ||
            (!frame.linked->time_receiver() && !frame.linked->time_tuple_ctor() &&
             !frame.linked->wide_int_ctor() && !frame.linked->wide_int_tuple_ctor() &&
             !frame.linked->wide_int_span_ctor()) ||
            frame.function->method->name != ".ctor" || address.kind != frame.linked->receiver.kind ||
            address.bits != 1 || address.frame != frame.id || address.index != index || address.read_only ||
            address.field || address.high || address.count || address.stack_backed || address.list_span ||
            index >= frame.variables.size()) site.error(3, "invalid linked record destination");
        return frame.variables[index];
    }

#include "vm/typed/linked_stream_task_execute.inc"
#include "vm/typed/linked_stream_memory_execute.inc"
#include "vm/typed/linked_json_execute.inc"
#include "vm/typed/linked_json_reader_execute.inc"
#include "vm/typed/linked_json_iteration_execute.inc"

    // An exponent reader can only follow the readonly borrow of argument
    // zero in ILogB. A nested getter must preserve that same frame identity.
    Value linked_exponent_source(const Frame& frame, Value address, Location site) {
        const auto origin = frame.linked->exponent_argument() ? frame.id : frame.variables.at(0).frame;
        if (!origin || address.frame != origin || address.kind != Kind::NativeAddress ||
            address.bits != 1 || !address.read_only || address.index || address.field || address.high ||
            address.count || address.stack_backed || address.list_span || address.sql_present)
            site.error(3, "invalid linked exponent borrow");
        const auto value = slot(address, site);
        if (value.kind != frame.linked->exponent_kind()) site.error(3, "invalid exponent source type");
        return value;
    }

    static uint32_t linked_thread_identity(const Frame& owner, Location site) {
        if (!owner.linked || !linked_thread_receiver(*owner.linked) || owner.variables.size() != 1)
            site.error(3, "missing Thread receiver");
        const auto self = owner.variables.front();
        if (self.kind != Kind::SyncPrimitive || self.bits <= sync_primitive::thread_tag ||
            self.frame || self.index || self.field || self.read_only || self.high || self.count ||
            self.stack_backed || self.sql_present || self.list_span)
            site.error(3, "invalid Thread identity");
        return self.bits & ~sync_primitive::thread_tag;
    }

    static bool thread_word(Value value, Kind kind, uint32_t id) {
        return id && value.kind == kind && value.bits == id && !value.frame && !value.index && !value.field &&
               !value.read_only && !value.high && !value.count && !value.stack_backed &&
               !value.sql_present && !value.list_span;
    }

#include "vm/typed/linked_stream_work_execute.inc"
#include "vm/typed/linked_stream_apm_execute.inc"

    void push_linked(std::deque<LinkedActivation>& calls, Frame& parent, const Instruction& ins,
                     const LinkedFunction& target) {
        const Location site{parent.function->method->token, ins.il, parent.function->origin};
        if (frames_.size() >= depth_ || sequence_ == UINT32_MAX) site.error(7, "linked call depth limit");
        if (parent.linked) {
            const auto it = parent.linked->edges.find(ins.il);
            if (it != parent.linked->edges.end() && it->second.kind == LinkedKind::StreamApm)
                return push_stream_apm(calls, parent, ins, target, site);
        }
        if (target.flush_worker() && !target.synchronized_flush())
            return push_stream_worker(calls, parent, ins, target, site);
        const bool element = !parent.linked && target.borrowed_element_ctor();
        const bool state_ctor = target.json_ctor();
        const bool reader_ctor = target.reader_ctor();
        const bool tuple_ctor = !parent.linked && target.time_tuple_ctor() &&
            linked_integer_tuple_tag(target.arguments.declaring);
        if (target.thread_state_frame() && (parent.linked ?
            !valid_linked_internal_call(*parent.linked, ins, parent.linked->edges.at(ins.il)) :
            !target.thread_alive() || !plan_.reference_statics))
            site.error(3, "invalid Thread state caller");
        const bool handle_ctor = target.string_handle_ctor() || target.thread_handle_ctor();
        if (target.string_handle_ctor() && (!parent.linked || ins.op != 0x73 || !parent.linked->string_pool_call() ||
            !valid_linked_internal_call(*parent.linked, ins, parent.linked->edges.at(ins.il))))
            site.error(3, "invalid string handle construction");
        const bool construct = ins.op == 0x73 ||
            ((element || state_ctor || reader_ctor || target.time_ctor() || target.rune_ctor() || tuple_ctor ||
              target.wide_int_ctor() || target.wide_int_span_ctor()) &&
             ins.op == 0x28);
        const bool wide_int = target.wide_int_call();
        const bool wide_int_recv = !construct && target.wide_int_receiver();
        const bool wide_int_span_recv = !construct && target.wide_int_span_receiver();
        const bool wide_int_ctor = construct &&
            (target.wide_int_ctor() || target.wide_int_tuple_ctor() || target.wide_int_span_ctor());
        const auto& signature = target.function.signature;
        const auto& tags = target.slots.parameters;
        const auto result = signature.result.kind;
        const auto receiver = target.receiver.kind;
        const bool rune_item = parent.linked && (parent.linked->rune_decoder() || parent.linked->rune_writer()) &&
                               target.borrowed_span_receiver() &&
                               target.borrow->view == Type{parent.linked->rune_span_kind()};
        const bool input = parent.linked && parent.linked->reader_scan() && target.borrowed_span_receiver() &&
            target.borrow->view == Type{Kind::ReadOnlyByteSpan};
        const bool parser_item = parent.linked && (parent.linked->utf8_parser() || parent.linked->json_parse_integer()) &&
            target.borrowed_span_receiver() && target.borrow->view == Type{Kind::ReadOnlyByteSpan};
        const bool escape = parent.linked && parent.linked->reader_escape() && target.borrowed_span_receiver() &&
            target.borrow->view == Type{Kind::ReadOnlyByteSpan};
        const bool item = (!parent.linked || input || rune_item || parser_item || escape) && target.borrowed_span_receiver();
        const bool span_ctor = construct && target.borrowed_span_ctor();
        const bool time_field = parent.linked && ins.op == 0x28 && !ins.constraint &&
            target.comparison_receiver() &&
            (target.receiver == parent.linked->time_storage_address(0) ||
             (target.receiver == Type{Kind::NativeAddress, 10} && parent.linked->offset_tick_local()));
        const bool exponent = parent.linked && ins.op == 0x28 && !ins.constraint &&
                              parent.linked->exponent_call(target);
        const bool compare = parent.linked && ins.op == 0x6f && ins.constraint && target.comparison_receiver();
        const bool initializer = target.exception_initializer();
        const bool sync_ctor = target.sync_initializer();
        const bool stream_factory = target.sync_factory();
        if ((stream_factory && (parent.linked || ins.op != 0x28 || !valid_linked_internal(target))) ||
            (sync_ctor && (!parent.linked ||
             !valid_linked_internal_call(*parent.linked, ins, parent.linked->edges.at(ins.il)))))
            site.error(3, "invalid synchronized stream frame");
        const bool boxed = ins.op == 0x6f && !ins.constraint && target.boxed_receiver();
        const bool rune = target.function.method && target.function.method->type == "System.Text.Rune" &&
                          valid_linked_internal(target);
        const bool rune_ctor = construct && rune && target.rune_ctor();
        const bool formatter = rune && target.rune_formatter() && !parent.linked && ins.op == 0x6f && !ins.constraint;
        const bool comparable = rune && target.rune_comparable() && !parent.linked && ins.op == 0x6f && !ins.constraint;
        const bool rune_override = rune && target.rune_object_override() && !parent.linked &&
            ins.op == 0x6f && ins.constraint >> 24 == 1 && target.function.method->flags == 0xc6;
        const bool rune_reader = rune &&
            (target.rune_formatter() ? formatter :
             target.rune_comparable() ? comparable : (ins.op == 0x28 || rune_override)) &&
            receiver == Kind::RuneAddress &&
            !construct && result == Kind::I32 &&
            (target.rune_encoder() || target.rune_comparison_reader() || tags.empty()) &&
            (!parent.linked || (parent.linked->module == target.module &&
                parent.function->owner == target.function.owner &&
                (tags.empty() ? (parent.linked->rune_value_source() || parent.linked->rune_instance_compare() ||
                                 parent.linked->rune_hash_override()) :
                 target.rune_equals_typed() ? parent.linked->rune_equals_object() :
                 target.rune_instance_compare() ? parent.linked->rune_comparable() :
                                parent.linked->rune_encoder() && !parent.linked->rune_writer())));
        const bool character = !parent.linked && ins.op == 0x28 && target.char_receiver();
        const bool json = target.json_receiver() && (ins.op == 0x28 || ((state_ctor || reader_ctor) && ins.op == 0x73)) &&
                          (!parent.linked || parent.linked->json_capture() || parent.linked->reader_ctor() ||
                           parent.linked->reader_iteration());
        const bool decimal = ins.op == 0x28 && target.decimal_receiver();
        const bool time = !construct && target.time_receiver() &&
            (ins.op == 0x28 || (parent.linked && parent.linked->time_comparer() &&
                               ins.op == 0x6f && ins.constraint >> 24 == 27) ||
                              (!parent.linked && ins.op == 0x6f && ins.constraint >> 24 == 1 &&
                               target.function.method->flags == 0xc6));
        const bool record_ctor = construct && (target.time_ctor() || tuple_ctor || (parent.linked && target.time_tuple_ctor()));
        const bool reference = (ins.op == 0x6f || ins.op == 0x28) &&
            (target.reference_accessor() || linked_thread_receiver(target));
        const bool helper = parent.linked && target.task_helper() &&
            valid_linked_internal_call(*parent.linked, ins, parent.linked->edges.at(ins.il));
        const bool task = result == Kind::TaskValue && (helper || target.task_stream());
        const bool value_task = result == Kind::ValueTaskInt && (target.async_memory() ||
                                (helper && target.value_factory()));
        const bool current_thread = result == Kind::SyncPrimitive && ins.op == 0x28 && !ins.constraint &&
            (parent.linked ? parent.linked->current_thread() && target.current_thread(true) &&
                valid_linked_internal_call(*parent.linked, ins, parent.linked->edges.at(ins.il)) :
                target.current_thread() && valid_linked_internal(target));
        if (signature.instance != (receiver != Kind::Void) || tags.size() != signature.parameters.size() ||
            (signature.instance && !initializer && !sync_ctor && !reference && !character && !compare && !time_field && !boxed && !json &&
             !time && !record_ctor && !helper && !handle_ctor && !wide_int_recv && !wide_int_span_recv && !wide_int_ctor &&
             !rune_ctor && !rune_reader && !exponent && receiver != Kind::DecimalAddress &&
             receiver != Kind::LinkedU32SpanAddress) ||
            (!initializer && !sync_ctor && construct != (signature.instance && result == Kind::Void && !target.date_parts() &&
                           !target.stream_receiver() &&
                           !target.builder_writer() &&
                           !(wide_int_span_recv && target.function.method->name == "Clear") &&
                           !(json && (target.json_setter() || target.reader_skip() || target.reader_scan())))) ||
            (!parent.linked && !item && !element && !json && !boxed && !target.time_call() && !tuple_ctor && !wide_int &&
                                        ((signature.instance && !reference && !decimal && !character && !rune_ctor && !rune_reader) ||
                                         (result != Kind::Void && result != Kind::IntPair && !target.sincos_pair() &&
                                          result != Kind::Exception && result != Kind::ExceptionDispatch &&
                                          result != Kind::ValueTuple && result != Kind::Rune && !task && !value_task && !current_thread && !stream_factory &&
                                          !linked_public_value(result) && !linked_wide_integer(result) &&
                                          !(linked_vector_kind(target.slots.result) == result && !target.arguments.empty()) &&
                                          !(result == Kind::ByteArray && (target.exposes_buffer() || target.stream_snapshot())) &&
                                          !(result == Kind::String && (target.trim_entry() || linked_literal_result(target) ||
                                              (target.string_pool_call() && valid_linked_internal(target))))))) ||
            (result == Kind::Rune && (!rune || target.slots.result != 0x11)) || result == Kind::RuneAddress ||
            (target.slots.result == 0x12) != (current_thread || stream_factory || result == Kind::Exception || result == Kind::ExceptionDispatch ||
                                             (task && signature.result.token == 0) ||
                                             (result == Kind::RuntimeType && parent.linked &&
                                              target.type_from_handle())) ||
            (metadata::record_shape::is_pair(target.slots.result) != (result == Kind::IntPair)) ||
            ((linked_tuple_arity(target.slots.result) != 0) != (result == Kind::ValueTuple)) ||
            (linked_record_arity(target.slots.result) && linked_record_type(target.slots.result) != signature.result) ||
            result == Kind::DecimalAddress || result == Kind::LinkedU64Address ||
            result == Kind::LinkedU32SpanAddress || result == Kind::FieldHandle ||
            (target.slots.result == 0x10) != (result == Kind::LinkedU32Reference) ||
            (target.slots.result == 0x15) != (result == Kind::LinkedU32Span || target.sincos_pair() ||
                                              target.json_span_empty() ||
                                              (target.wide_int_static() && result == Kind::NativePair) ||
                                              (task && signature.result.token == 1) ||
                                              (value_task && signature.result.token == 0) ||
                                              (target.reader_iteration() && result == Kind::ReadOnlyByteSpan)))
            site.error(3, "invalid linked call shape");
        if (span_ctor && !element &&
            (!parent.linked || !parent.linked->borrowed_span_slice() || target.borrowed_element_ctor() ||
             parent.linked->borrow != target.borrow || parent.function->owner != target.function.owner))
            site.error(3, "invalid linked constructor owner");
        if (rune_ctor && (parent.linked ? parent.function->owner != target.function.owner ||
                          parent.linked->module != target.module : target.function.method->flags != 0x1886u))
            site.error(3, "invalid Rune constructor owner");
        const bool copy_shape = tags.size() == 2 && tags[0] == 0x10 && tags[1] == 0x08;
        const bool integer_ctor = !span_ctor && tags.size() == 1 && tags[0] >= 8 && tags[0] <= 11;
        const bool parts_ctor = receiver == Kind::DecimalAddress && tags.size() == 5 &&
            tags[0] == 8 && tags[1] == 8 && tags[2] == 8 && tags[3] == 2 && tags[4] == 5;
        if (construct && !initializer && !sync_ctor && !element && !record_ctor && !state_ctor &&
            !reader_ctor && !rune_ctor && !handle_ctor && !wide_int_ctor &&
            ((!span_ctor && receiver != Kind::DecimalAddress) || (!copy_shape && !integer_ctor && !parts_ctor)))
            site.error(3, "invalid linked value constructor");
        const auto first = signature.instance && !construct ? 1u : 0u;
        auto args = parent.take(tags.size() + first);
        if (parent.linked && parent.linked->sync_stream_receiver()) {
            const auto inner = memory_streams_.synchronized_inner(parent.variables.front().bits);
            const auto local = parent.function->signature.parameters.size() + 1;
            if (!inner || parent.linked->stream_route != target.stream_route || args.empty() ||
                args.front().kind != Kind::IoRecord || args.front().bits != inner ||
                parent.variables.at(local).bits != inner || args.front().frame || args.front().field)
                site.error(3, "invalid synchronized stream identity");
            if (target.monitor()) {
                if (ins.op != 0x28 || first ||
                    (target.function.method->name == "Enter"
                        ? args.size() != 2 || args[1].frame != parent.id || args[1].index != local + 1
                        : target.function.method->name != "Exit" || args.size() != 1))
                    site.error(3, "invalid synchronized stream monitor call");
            } else {
                if (!target.stream_receiver() || ins.op != 0x6f || !first || !owns_monitor(args.front()) ||
                    parent.variables.at(local + 1).bits != 1 || args.size() != local)
                    site.error(3, "invalid synchronized stream forwarding");
                for (size_t i = 1; i < args.size(); ++i) {
                    const auto& source = parent.variables.at(i);
                    if (args[i].bits != source.bits || args[i].kind != source.kind)
                        site.error(3, "invalid synchronized stream argument");
                }
            }
        }
        if (rune_ctor && ins.op == 0x28) {
            if (parent.stack.empty()) site.error(3, "missing Rune destination");
            const auto self = parent.stack.back();
            if (!linked_rune_address(self) || self.frame != parent.id ||
                (parent.linked ? linked_rune_destination(parent, self, site).kind != Kind::Void :
                                 !linked_rune_value(slot(self, site))))
                site.error(3, "invalid Rune destination");
        }
        if (initializer) {
            if (!parent.linked || !linked_exception_call(*parent.linked, ins, target))
                site.error(3, "invalid exception initializer");
            if (!construct) {
                const auto self = linked_exception_value(args.front(), 0x12, site);
                if (!self.bits || parent.variables.front().kind != Kind::Exception ||
                    parent.variables.front().bits != self.bits)
                    site.error(3, "invalid exception initializer receiver");
            }
        } else if (sync_ctor && first) {
            const auto self = args.front();
            const auto& source = parent.variables.front();
            if (ins.op != 0x28 || !parent.linked->sync_initializer() || !stream_argument(self) ||
                !self.bits || self.bits != source.bits)
                site.error(3, "invalid synchronized stream base receiver");
        } else if (helper && first) {
            linked_task_receiver(parent, target, args.front(), site);
        } else if (reference) {
            // callvirt checks null at the caller. For call, the first
            // dereference in the managed body owns the exception and offset.
            auto& self = args.front();
            if (ins.op == 0x6f) site.nonnull(self);
            if (self.kind == Kind::Null && !self.bits) self.kind = receiver;
            if (target.time_comparer()) {
                if (self.kind != receiver || ins.op != 0x6f || self.bits != target.receiver.token + 1u ||
                    self.field || self.frame || self.stack_backed || !valid_linked_internal(target))
                    site.error(3, "invalid closed comparer receiver");
            } else if (linked_thread_receiver(target)) {
                if (self.kind != receiver || !tags.empty() || result != Kind::I32 ||
                    (self.bits && self.bits <= sync_primitive::thread_tag) || self.field || self.index ||
                    self.frame || self.count || self.high || self.stack_backed)
                    site.error(3, "invalid linked thread receiver");
                if (parent.linked && target.thread_state_frame() &&
                    (parent.variables.size() != 1 || parent.variables.front().bits != self.bits))
                    site.error(3, "changed Thread receiver");
            } else if (target.calendar_receiver()) {
                if (self.kind != receiver || (!tags.empty() && !target.time_parameter()) ||
                    result != (target.slots.result == 13 ? Kind::F64 : Kind::I32) ||
                    (self.bits && !calendars_.instance(self.bits, target.receiver.token)))
                    site.error(3, "invalid linked calendar receiver");
            } else if (target.trim_entry() || target.trim_helper()) {
                if (self.kind != Kind::String || self.frame || self.field || self.index || self.count ||
                    self.stack_backed || self.high || self.read_only || self.list_span || self.sql_present ||
                    result != Kind::String || !valid_linked_internal(target) ||
                    (target.trim_helper() && (!parent.linked || ins.op != 0x28 ||
                        parent.linked->module != target.module || parent.variables.front().bits != self.bits)))
                    site.error(3, "invalid Trim receiver");
            } else if (target.sync_stream_receiver() || target.synchronized_flush() || target.synchronized_buffer()) {
                const auto inner = memory_streams_.synchronized_inner(self.bits);
                const bool empty = target.stream_route == StreamRoute::SyncNull;
                const bool forwarding = parent.linked &&
                    ((parent.linked->synchronized_flush() && !parent.linked->task_override() &&
                      target.synchronized_flush() && target.task_override()) ||
                     (parent.linked->synchronized_buffer() && parent.linked->async_memory() &&
                      target.synchronized_buffer() && target.async_override())) &&
                    self.bits == parent.variables.front().bits;
                const bool action = parent.linked && parent.linked->flush_callback() && target.sync_stream_receiver() &&
                    target.function.method->name == "Flush" && self.bits == parent.variables.at(1).bits;
                if ((parent.linked && !forwarding && !action) || self.kind != Kind::IoRecord || !inner ||
                    self.frame || self.field ||
                    !(empty ? memory_streams_.is_null_instance(inner) : memory_streams_.is_memory_instance(inner)))
                    site.error(3, "invalid synchronized stream receiver");
            } else if ((!tags.empty() && !target.string_indexer() && !target.string_char_test() &&
                        !target.stream_receiver() && !target.builder_receiver()) ||
                       self.kind != receiver || (target.stream_receiver() ?
                           !(target.null_stream_receiver() ? memory_streams_.is_null_instance(self.bits) :
                                                             memory_streams_.is_memory_instance(self.bits)) :
                           result != (target.builder_writer() ? Kind::Void : Kind::I32)))
                site.error(3, "invalid linked reference receiver");
            if (target.builder_receiver()) {
                if (self.index || self.frame || self.field || self.stack_backed || self.count || self.high)
                    site.error(3, "invalid builder receiver");
                if (self.bits) self.index = builders_.chunk_count(self.bits);
            }
        } else if (item) {
            auto& self = args.front();
            if (self.kind != address_kind(target.borrow->view.kind)) site.error(3, "invalid linked span receiver");
            if (input) {
                const auto& source = parent.variables.front();
                const bool local = parent.function->method->name == "SkipWhiteSpace";
                if (!self.read_only || (local ? self.frame != parent.id || self.index != 1 || self.field :
                    self.frame != source.frame || self.index != source.index ||
                    self.field != static_cast<uint32_t>(LinkedField::JsonBuffer)))
                    site.error(3, "invalid JSON buffer borrow");
            } else if (!parent.linked && !self.frame && self.bits && !self.index &&
                       (self.field >> 24) == 4 && plan_.fields.count(self.field) &&
                       !plan_.fields.at(self.field).is_static && value_field(self.field) &&
                       plan_.fields.at(self.field).type == target.borrow->view &&
                       is_ref_struct_span(target.borrow->view.kind)) {
                // slot() revalidates the owning layout and resolves the span index
                // again on use, preserving the original frame and GC ownership.
                if (self.read_only && target.borrow->writable())
                    site.error(3, "readonly span field borrow");
            } else if (self.frame != parent.id ||
                       (escape && (!self.read_only || self.field || (self.index != 1 && self.index != 2) ||
                                   (tags.size() == 2 && self.index != 2))) ||
                       (parser_item && (!self.read_only || self.field ||
                         self.index != (parent.linked->json_parse_integer() ? 1u : 0u))) ||
                       (rune_item && (self.index != (parent.linked->rune_writer() ? 1u : 0u) ||
                                      !self.read_only || target.module != parent.linked->module))) {
                site.error(3, "invalid linked span owner");
            }
            self.kind = Kind::LinkedU32SpanAddress;
            self.read_only = true;
            borrowed_span(target, self, site);
        } else if (json && (target.reader_iteration() || (parent.linked && parent.linked->reader_iteration()))) {
            if (!first) site.error(3, "missing reader iteration receiver");
            borrow_json_reader(target, parent, args.front(), site);
        } else if (json && !state_ctor && !reader_ctor) {
            auto& self = args.front();
            const bool setter = target.json_setter();
            const bool readable = receiver == Kind::JsonTextAddress ? result == Kind::String :
                                  receiver == Kind::JsonStateAddress ? result == Kind::JsonReadSettings :
                                  receiver == Kind::JsonReadSettingsAddress ? result == Kind::I32 :
                                  (result == Kind::I32 || result == Kind::I64 || target.json_capture());
            const bool nested = parent.linked && parent.linked->json_capture() && self.read_only &&
                self.frame == parent.variables.at(0).frame && self.index == parent.variables.at(0).index &&
                receiver == Kind::JsonReaderAddress && parent.function->owner == target.function.owner;
            const bool initializing = parent.linked && parent.linked->reader_ctor() &&
                self.frame == parent.id && self.index == parent.variables.at(0).index &&
                (receiver == Kind::JsonReadSettingsAddress ?
                    self.field == static_cast<uint32_t>(LinkedField::JsonStateOptions) :
                    target.reader_writer() && !self.field && parent.function->owner == target.function.owner);
            if (!first || self.kind != receiver ||
                (!initializing && ((parent.linked ? !nested : self.frame != parent.id) || self.field)) ||
                (setter ? self.read_only || result != Kind::Void : !tags.empty() || !readable))
                site.error(3, "invalid linked JSON receiver");
            self.read_only = !setter;
        } else if (wide_int_recv) {
            if (!first) site.error(3, "missing wide integer receiver");
            auto& self = args.front();
            linked_wide_source(self, target.wide_int_kind(), site);
            self.read_only = true;
        } else if (wide_int_span_recv) {
            if (!first || !parent.linked || !parent.linked->wide_int_call())
                site.error(3, "invalid wide span receiver");
            auto& self = args.front();
            if (self.kind != Kind::LinkedU32SpanAddress || !self.frame)
                site.error(3, "invalid wide span address");
            const auto& view = slot(self, site);
            if (view.kind != Kind::LinkedU32Span || !view.stack_backed ||
                (target.receiver == linked_wide_span_address && view.read_only))
                site.error(3, "invalid wide span storage");
            self.read_only = true;
        } else if (time) {
            const bool argument = target.time_conversion() || target.time_offset() || target.time_object_argument();
            const auto parameters = target.date_parts() || target.date_units() ? signature.parameters.size() :
                target.time_wrap() || target.time_with_kind() || target.clock_range() ? 2u : argument ? 1u : 0u;
            if (!first || tags.size() != parameters || (result == Kind::Void) != target.date_parts())
                site.error(3, "invalid linked time receiver");
            auto& self = args.front();
            const Type value{target.time_kind()};
            const bool local = parent.linked && self.frame == parent.id && self.bits == 1 &&
                (parent.linked->time_argument(self.index, value) || parent.linked->time_temporary(self.index, value));
            const bool inherited = parent.linked && parent.linked->time_receiver() &&
                parent.function->owner == target.function.owner;
            if ((!parent.linked && self.frame && self.frame != parent.id) ||
                (parent.linked && (!self.read_only || self.kind != receiver || (!local && !inherited))))
                site.error(3, "invalid linked time source scope");
            self.read_only = true;
            linked_time_source(self, target.time_kind(), site);
        } else if (exponent) {
            if (!first || !tags.empty()) site.error(3, "invalid exponent getter");
            linked_exponent_source(parent, args.front(), site);
        } else if (time_field) {
            const auto& self = args.front();
            const bool local = parent.linked->offset_tick_local() && !self.field &&
                self.index < parent.variables.size() && self.index + 1 == parent.variables.size() &&
                parent.variables[self.index].kind == Kind::I64;
            const bool field = (self.field >> 24) == 4 &&
                               parent.linked->time_storage_address(self.index) == target.receiver;
            if (!first || !self.read_only || self.kind != receiver || self.frame != parent.id ||
                (!field && !local) || self.bits != 1 || self.high || self.count || self.stack_backed || self.list_span)
                site.error(3, "invalid linked time receiver");
        } else if (boxed) {
            const auto& self = args.front();
            site.nonnull(self);
            if (tags.size() != 1) site.error(3, "invalid linked interface parameters");
            if (parent.linked) {
                if (parent.linked->slots.parameters.size() != 1 || parent.linked->module != target.module ||
                    self.index != boxed_payload || linked_box(self, site).tag != parent.linked->slots.parameters.front())
                    site.error(3, "invalid linked interface box");
            } else if (target.boxed_kind() == Kind::Void || target.boxed_kind() != linked_heap_box(self)) {
                site.error(3, "wrong linked heap box");
            }
        } else if (compare) {
            auto& self = args.front();
            const auto value = receiver == Kind::NativeAddress ? Kind::I64 : Kind::I32;
            if (parent.linked->wide_int_hash_combine()) {
                if (receiver != Kind::NativeAddress || self.kind != receiver || self.frame != parent.id ||
                    self.field || self.stack_backed || self.list_span || slot(self, site).kind != Kind::I64)
                    site.error(3, "invalid HashCode comparison receiver");
                self.read_only = true;
            } else if (!parent.linked->comparison_guard() || tags.size() != 1 ||
                tags.front() != parent.linked->slots.parameters.front() ||
                !self.read_only || self.kind != receiver || self.frame != parent.id || self.index || self.field ||
                self.stack_backed || self.list_span || slot(self, site).kind != value)
                site.error(3, "invalid linked comparison receiver");
        } else if (formatter || comparable) {
            const auto& self = args.front();
            if (!first || tags.size() != (formatter ? 4u : 1u) || self.kind != Kind::Object || !self.bits ||
                self.frame || self.field || self.index || self.count || self.high || self.stack_backed ||
                self.list_span || self.sql_present || self.read_only || !storage_.boxed(self.bits, Kind::Rune))
                site.error(3, formatter ? "invalid Rune format box" : "invalid Rune comparable box");
        } else if (rune_reader) {
            auto& self = args.front();
            if (parent.linked && !self.read_only) site.error(3, "mutable linked Rune receiver");
            if (parent.linked && !parent.linked->rune_value_source()) {
                const auto& source = parent.variables.front();
                const bool compare_arg = parent.linked->rune_instance_compare() &&
                    self.frame == parent.id && self.index == 1;
                if (!compare_arg && (self.frame != source.frame || self.index != source.index))
                    site.error(3, "invalid forwarded Rune receiver");
            } else if (self.frame != parent.id || (parent.linked && self.index)) {
                site.error(3, "invalid Rune argument address");
            }
            self.read_only = true;
            if (!linked_rune_address(self, true) || !linked_rune_value(slot(self, site)))
                site.error(3, "invalid Rune reader receiver");
        } else if (character) {
            auto& self = args.front();
            if (self.kind != Kind::CharAddress || result != Kind::I32)
                site.error(3, "invalid linked Char receiver");
            // Never change the access of aliases in the suspended caller.
            self.read_only = true;
        } else if (decimal) {
            if (!first || args.front().kind != Kind::DecimalAddress ||
                (args.front().field ? parent.linked || !args.front().read_only : args.front().frame != parent.id))
                site.error(3, "invalid linked Decimal receiver");
            // Narrow only our copy; the caller may still write through its aliases.
            args.front().read_only = true;
            linked_argument(args.front(), receiver, 0x10, site);
        } else if (first) linked_argument(args.front(), receiver, 0x10, site);
        for (size_t i = 0; i < tags.size(); ++i) {
            auto& arg = args[first + i];
            const auto kind = signature.parameters[i].kind;
            if (wide_int && target.wide_int_object_argument() && kind == Kind::Object && tags[i] == 0x1c) {
                if (arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind == Kind::Null && arg.bits))
                    site.error(3, "invalid linked wide object argument");
                continue;
            }
            if (wide_int && target.wide_int_static() && kind == Kind::NativeAddress &&
                target.slots.out_parameters == 4 && i == 2 && tags[i] == 0x10) {
                linked_wide_output(arg, target.function.method->type == "System.Int128"
                                        ? Kind::Int128Bits : Kind::UInt128Bits, site);
                continue;
            }
            if (wide_int && target.wide_int_span_ctor() && kind == Kind::StackPtr && tags[i] == 0x0f) {
                if (arg.kind != Kind::StackPtr || arg.read_only || arg.index > blocks_.size(arg.bits))
                    site.error(3, "invalid wide span pointer argument");
                continue;
            }
            if (wide_int && target.wide_int_span_ctor() && kind == Kind::LinkedU32Reference && tags[i] == 0x10) {
                if (arg.kind != Kind::LinkedU32Reference || !arg.stack_backed ||
                    (target.receiver == linked_wide_span_address && arg.read_only))
                    site.error(3, "invalid wide span reference argument");
                continue;
            }
            if (wide_int && (target.wide_int_div_slow() || target.wide_int_span()) &&
                kind == Kind::LinkedU32Span && tags[i] == 0x15) {
                if (arg.kind != Kind::LinkedU32Span || !arg.stack_backed ||
                    (signature.parameters[i] == linked_wide_int_span && arg.read_only))
                    site.error(3, "invalid wide span argument");
                continue;
            }
            if (wide_int && target.wide_int_min_max() &&
                (tags[i] == linked_int128_tag || tags[i] == linked_uint128_tag)) {
                if (arg.kind != kind || !linked_wide_integer(kind) || arg.frame || arg.field ||
                    arg.read_only || arg.stack_backed || arg.list_span || arg.sql_present)
                    site.error(3, "invalid wide MinMax argument");
                continue;
            }
            if (target.thread_handle_ctor() || target.thread_keep_alive()) {
                const bool keep = target.thread_keep_alive();
                const auto identity = linked_thread_identity(parent, site);
                if (i || tags[i] != (keep ? 28 : 0x18) || !thread_word(arg, keep ? Kind::SyncPrimitive : Kind::I64,
                    keep ? sync_primitive::thread_tag | identity : identity))
                    site.error(3, "invalid thread state argument");
                continue;
            }
            if (handle_ctor) {
                if (i || tags[i] != 0x10 || signature.parameters[i] != linked_string_slot ||
                    !string_pool_address(parent, arg, false))
                    site.error(3, "invalid string handle argument");
                continue;
            }
            if (boxed) {
                // Nested Convert calls lend only ldnull. An application may
                // forward its checked provider unchanged through this frame.
                const bool empty = arg.kind == Kind::Null && !arg.bits;
                const bool provider = !parent.linked && arg.kind == Kind::InvariantCulture &&
                                      (!arg.bits || strings_.number_provider_handle(arg.bits));
                if (signature.parameters[i] != number_provider || tags[i] != 0x12 || (!empty && !provider) ||
                    arg.frame || arg.field || arg.index || arg.count || arg.high || arg.read_only ||
                    arg.stack_backed || arg.list_span || arg.sql_present)
                    site.error(3, "invalid linked format provider");
                continue;
            }
            if (kind == Kind::RuntimeType) {
                if (!parent.linked || tags[i] != 0x12 || arg.kind != kind || arg.frame || arg.field ||
                    arg.stack_backed || arg.bits >> 24 != 2 || !target.module->classes.count(arg.bits) ||
                    target.function.method->type != "System.Type" || !valid_linked_internal(target))
                    site.error(3, "invalid linked runtime type");
                continue;
            }
            if (target.async_memory() && !i) {
                if (parent.linked || ins.op != 0x6f || tags[i] != 0x15 || arg.kind != kind ||
                    arg.frame || arg.high || arg.field || arg.stack_backed || arg.list_span || arg.sql_present ||
                    (!target.readonly_array() && arg.read_only))
                    site.error(3, "invalid stream memory argument");
                const auto length = arg.bits ? bytes_.size(arg.bits) : 0u;
                if (arg.index > length || arg.count > length - arg.index)
                    site.error(3, "stream memory extent");
                continue;
            }
            if (target.stream_segment()) {
                if (parent.linked || ins.op != 0x6f || i || tags[i] != 0x10 ||
                    kind != Kind::ByteSegmentAddress || target.slots.out_parameters != 1)
                    site.error(3, "invalid stream segment argument");
                stream_segment_output(parent, arg, site);
                continue;
            }
            if (target.stream_span_argument() && !i) {
                if (tags[i] != 0x15 || arg.kind != kind || arg.frame || arg.field || arg.list_span ||
                    arg.high || arg.sql_present || (!target.stream_writer() && arg.read_only))
                    site.error(3, "invalid stream byte span argument");
                stream_view_bounds(arg, site);
                if (parent.linked) {
                    const auto& owner = *parent.linked;
                    const auto& original = parent.variables.at(1);
                    if (owner.async_memory()) {
                        if (!target.span_transfer() || ins.op != 0x6f || owner.module != target.module ||
                            owner.readonly_array() != target.stream_writer() ||
                            parent.variables.front().bits != args.front().bits ||
                            arg.bits != original.bits || arg.index != original.index || arg.count != original.count ||
                            arg.read_only != owner.readonly_array() || arg.stack_backed)
                            site.error(3, "invalid memory span forwarding");
                        continue;
                    }
                    const bool loop = target.stream_read_loop();
                    if (target.stream_writer() || owner.module != target.module ||
                        parent.variables.front().bits != args.front().bits ||
                        (loop ? !owner.stream_read_entry() || ins.op != 0x28
                              : !owner.stream_read_loop() || !target.span_transfer() || ins.op != 0x6f))
                        site.error(3, "invalid stream read receiver");
                    // Only the original writable array window, its corresponding
                    // span, or the suffix selected by Slice can cross this edge.
                    const auto start = owner.exact_array() ? parent.variables.at(2).bits : original.index;
                    const auto count = owner.exact_array() ? parent.variables.at(3).bits : original.count;
                    if (arg.bits != original.bits || arg.stack_backed != original.stack_backed ||
                        original.read_only || arg.index < start || (loop && arg.index != start) ||
                        arg.index - start > count || arg.count != count - (arg.index - start))
                        site.error(3, "invalid stream read window");
                } else if (target.stream_read_loop() || ins.op != 0x6f) {
                    site.error(3, "invalid stream span entry");
                }
                arg.read_only = target.stream_writer();
                continue;
            }
            if (kind == Kind::IoRecord && (stream_factory || sync_ctor)) {
                if (stream_factory && arg.kind == Kind::Null && !arg.bits) arg.kind = Kind::IoRecord;
                if (i || tags[i] != 0x12 || !stream_argument(arg) || (sync_ctor &&
                    (!construct || !arg.bits || arg.bits != parent.variables.front().bits)))
                    site.error(3, "invalid synchronized stream argument");
                continue;
            }
            if (kind == Kind::IoRecord && (target.stream_transfer() || target.copy_validator())) {
                if (parent.linked && target.async_copy() &&
                    (!parent.linked->async_copy() || !first || parent.linked->async_copy_override() ||
                     args.front().bits != parent.variables.at(0).bits || arg.bits != parent.variables.at(1).bits ||
                     (target.async_copy_override() && parent.linked->slots.parameters.back() == 8 &&
                      args.at(2).bits != parent.variables.at(2).bits)))
                    site.error(3, "invalid asynchronous copy receiver");
                if (i || tags[i] != 0x12 || arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind != Kind::IoRecord && !(arg.kind == Kind::Null && !arg.bits)) ||
                    (target.stream_route == StreamRoute::NullSink ? !memory_streams_.is_null_instance(arg.bits) :
                     arg.bits && !memory_streams_.is_memory_instance(arg.bits) &&
                     !(target.stream_route == StreamRoute::NullSource && memory_streams_.is_null_instance(arg.bits))))
                    site.error(3, "invalid linked stream argument");
                continue;
            }
            if (parent.linked && parent.linked->stream_transfer() && kind == Kind::ByteArray &&
                target.readonly_array() && (target.array_transfer() || target.async_override())) {
                // Reborrow the projected array for the lifetime of Write. It
                // keeps its own identity if the destination replaces _buffer.
                const auto source = memory_streams_.memory_fields(parent.variables.front().bits);
                const bool task_write = target.async_override();
                if (ins.op != 0x6f || i || tags[i] != 0x1d || args.size() != (task_write ? 5u : 4u) ||
                    (task_write && (!target.null_stream_receiver() || !parent.linked->async_copy_override() ||
                                    args[4].bits != parent.variables.at(3).bits)) ||
                    args.front().bits != parent.variables.at(1).bits || !source.open ||
                    arg.kind != Kind::ByteArray || arg.frame != parent.id || !arg.read_only ||
                    arg.field || arg.stack_backed || arg.list_span || arg.bits != source.buffer ||
                    args[2].kind != Kind::I32 || args[3].kind != Kind::I32 ||
                    args[2].bits < source.origin || args[2].bits > source.length ||
                    args[3].bits > source.length - args[2].bits)
                    site.error(3, "invalid linked stream source");
                arg.frame = 0;
                continue;
            }
            if (const auto vector = linked_vector_kind(tags[i]); vector != Kind::Void) {
                if (target.arguments.empty() || signature.instance || kind != vector ||
                    (arg.kind != kind && (arg.kind != Kind::Null || arg.bits)) || arg.index || arg.frame ||
                    arg.field || arg.count || arg.high || arg.read_only || arg.stack_backed || arg.list_span ||
                    arg.sql_present)
                    site.error(3, "invalid linked vector argument");
                arg.kind = kind;
                continue;
            }
            if (kind == Kind::CharArray) {
                if (parent.linked || (ins.op != 0x6f && ins.op != 0x28) || i || tags[i] != 0x1d ||
                    !target.trim_array_entry() || arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    arg.index || arg.count || arg.high || arg.sql_present ||
                    (arg.kind != Kind::CharArray && !(arg.kind == Kind::Null && !arg.bits)))
                    site.error(3, "invalid linked Char array argument");
                arg.kind = Kind::CharArray;
                arg.read_only = true;
                continue;
            }
            if (kind == Kind::ByteArray) {
                if (parent.linked && parent.linked->async_memory()) {
                    const auto& original = parent.variables.at(1);
                    const bool inherited = parent.linked->synchronized_buffer() &&
                                           target.synchronized_buffer() && target.async_override();
                    if (ins.op != 0x6f || !first || i || tags[i] != 0x1d ||
                        (!inherited && !target.array_transfer()) ||
                        target.readonly_array() != parent.linked->readonly_array() ||
                        args.size() != (inherited ? 5u : 4u) ||
                        (inherited && args[4].bits != parent.variables.at(2).bits) ||
                        args.front().bits != parent.variables.front().bits || arg.frame || arg.field ||
                        arg.stack_backed || arg.list_span || arg.sql_present || arg.high || arg.count || arg.index ||
                        arg.kind != Kind::ByteArray || !arg.bits || arg.read_only != target.readonly_array() ||
                        arg.bits != (original.bits ? original.bits : empty_byte_segment_) ||
                        args[2].bits != original.index || args[3].bits != original.count)
                        site.error(3, "invalid stream segment forwarding");
                    continue;
                }
                const bool validate = target.buffer_validator();
                // Neither wrapper nor override may substitute another buffer,
                // change offset/count or direct the nested call to another receiver.
                const bool forward = parent.linked && parent.linked->async_stream() && !validate;
                const bool synchronized = parent.linked && parent.linked->sync_stream_receiver() &&
                    target.array_transfer() && parent.linked->readonly_array() == target.readonly_array();
                if (forward && (ins.op != 0x6f || !first ||
                    target.async_override() == parent.linked->async_override() ||
                    target.array_transfer() != parent.linked->async_override() ||
                    target.readonly_array() != parent.linked->readonly_array() ||
                    args.front().bits != parent.variables.front().bits ||
                    args.at(2).bits != parent.variables.at(2).bits || args.at(3).bits != parent.variables.at(3).bits))
                    site.error(3, "invalid stream forwarding window");
                if (i || tags[i] != 0x1d || arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind != Kind::ByteArray && !(arg.kind == Kind::Null && !arg.bits)) ||
                    (validate || forward || synchronized ? !parent.linked || !parent.linked->array_argument() ||
                        arg.read_only != parent.linked->readonly_array() || arg.bits != parent.variables.at(1).bits
                        : parent.linked || arg.read_only || !target.array_argument()))
                    site.error(3, "invalid linked byte array argument");
                arg.kind = Kind::ByteArray;
                arg.read_only = validate || target.readonly_array();
                continue;
            }
            if (target.json_format_error()) {
                if (!parent.linked || !parent.linked->reader_integer() || target.module != parent.linked->module ||
                    first || i || tags[i] != 0x11 || arg.kind != Kind::I32 || arg.frame || arg.field || arg.high ||
                    arg.read_only || arg.stack_backed || arg.index || arg.count || arg.list_span || arg.sql_present)
                    site.error(3, "invalid JSON numeric type");
                continue;
            }
            if ((target.json_boolean_thrower() || target.json_number_thrower() || target.json_token_error() ||
                 target.json_comparison_thrower() || target.json_string_thrower() || target.json_string_test()) &&
                tags[i] == 0x11 && kind == Kind::I32) {
                // JsonTokenType is a byte-backed TypeDef in the JSON module.
                // A diagnostic call may not transfer a borrow or a boxed value.
                if (!parent.linked || target.module != parent.linked->module || first)
                    site.error(3, "invalid linked JSON enum caller");
                const auto& caller = *parent.linked;
                const bool argument = target.json_token_error() ?
                    (tags.size() == 1 ? i == 0 && caller.json_comparison_thrower() :
                     i == 1 && (caller.json_boolean_thrower() || caller.json_number_thrower() ||
                                caller.json_string_thrower())) :
                    i == 0 && (target.json_boolean_thrower() ? caller.reader_boolean() :
                               target.json_number_thrower() ? caller.reader_try_integer() :
                               target.json_string_thrower() ? caller.reader_copy() || caller.reader_string() :
                               caller.reader_text() && !caller.reader_text_helper() && !caller.reader_escape());
                if (!argument ||
                    arg.kind != kind || arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    arg.index || arg.count || arg.high || arg.read_only || arg.sql_present ||
                    !valid_linked_internal(target))
                    site.error(3, "invalid linked JSON enum argument");
                arg = linked_value(arg, 5);
                continue;
            }
            if (target.reader_thrower()) {
                if (!parent.linked || !parent.linked->reader_diagnostic() || first || tags.size() != 4 || arg.kind != kind)
                    site.error(3, "invalid JSON diagnostic argument");
                if (i == 0) {
                    const auto& self = parent.variables.front();
                    if (arg.frame != self.frame || arg.index != self.index || arg.field ||
                        slot(arg, site).kind != Kind::JsonReader)
                        site.error(3, "invalid JSON diagnostic reader");
                    arg.read_only = true;
                } else if (arg.field || arg.frame || arg.stack_backed ||
                           (kind == Kind::ReadOnlyByteSpan && (arg.bits || arg.index || arg.count)))
                    site.error(3, "invalid JSON diagnostic storage");
                if (i == 2) arg.bits = static_cast<uint8_t>(arg.bits);
                continue;
            }
            if (reader_ctor || target.reader_writer()) {
                if (!json || arg.kind != kind || arg.frame || arg.field || arg.stack_backed)
                    site.error(5, "invalid reader argument or non-managed byte storage");
                continue;
            }
            if (state_ctor) {
                if (!json || arg.kind != kind || arg.frame || arg.field || arg.stack_backed ||
                    (parent.linked && parent.linked->json_capture() ? tags.size() != json_part_count : tags.size() != 1) ||
                    (kind == Kind::LinkedJsonPart && arg.index != signature.parameters[i].token))
                    site.error(3, "invalid JSON state argument");
                continue;
            }
            if (span_ctor && !i) {
                if (element) arg = linked_element_reference(*target.borrow, arg, site);
                if (arg.kind != Kind::LinkedU32Reference || !arg.read_only || (!element && arg.frame) || arg.field ||
                    arg.kind != kind) site.error(3, "invalid linked span offset argument");
                continue;
            }
            if (kind == Kind::ReadOnlyObjectAddress && target.monitor_wait_bridge()) {
                if (i || tags[i] != 0x11 || !parent.linked || !parent.linked->monitor_wait_wrapper() ||
                    parent.function->owner != target.function.owner || parent.linked->module != target.module)
                    site.error(3, "invalid Monitor handle transfer");
                (void)monitor_gate(parent, arg, site);
                continue;
            }
            if (kind == Kind::Object && parent.linked && parent.linked->string_guard()) {
                // ThrowIfNull observes only the identity of this invocation's string.
                if (i || tags[i] != 0x1c || target.function.method->type != "System.ArgumentNullException" ||
                    target.function.method->name != "ThrowIfNull" || arg.kind != Kind::String ||
                    arg.frame || arg.field || arg.stack_backed || arg.list_span)
                    site.error(3, "invalid string null check");
                if (arg.bits) strings_.text(arg.bits);
                continue;
            }
            if (kind == Kind::Object && tags[i] == 0x1c &&
                (target.monitor() || (parent.linked && (parent.linked->monitor() || parent.linked->stream_transfer() ||
                 parent.linked->copy_validator() || parent.linked->sync_factory() || parent.linked->string_pool_call()) &&
                 target.function.method->type == "System.ArgumentNullException" &&
                 target.function.method->name == "ThrowIfNull"))) {
                // The caller verified the exact identity-only argument. Keep
                // its original kind, including an active Thread or an array.
                if (arg.frame || arg.field || arg.stack_backed || arg.list_span)
                    site.error(3, "invalid Monitor object borrow");
                continue;
            }
            if (signature.parameters[i] == Type{Kind::ByRef, 2} && target.monitor()) {
                if (tags[i] != 0x10 || arg.kind != Kind::ByRef || arg.read_only ||
                    (!arg.frame && !arg.field) || arg.stack_backed || arg.list_span)
                    site.error(3, "invalid Monitor Boolean borrow");
                continue;
            }
            if (time && target.time_object_argument() && kind == Kind::Object && tags[i] == 0x1c) {
                // The verifier required an object. Keep its runtime kind until
                // isinst so that a foreign box, a string and null stay distinct.
                if (arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind == Kind::Null && arg.bits))
                    site.error(3, "invalid linked time object argument");
                continue;
            }
            if (rune && target.rune_object_argument() && kind == Kind::Object && tags[i] == 0x1c) {
                if (arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind == Kind::Null && arg.bits))
                    site.error(3, "invalid linked Rune object argument");
                continue;
            }
            if (decimal && kind == Kind::Object && tags[i] == 0x1c) {
                // Preserve the box tag through ldarg and isinst. No frame
                // address or view can be imported as an object reference.
                if (arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    (arg.kind != Kind::BoxedDecimal && arg.kind != Kind::Object &&
                     arg.kind != Kind::Array && arg.kind != Kind::Delegate &&
                     arg.kind != Kind::String && arg.kind != Kind::Exception &&
                     arg.kind != Kind::BoxedStruct && !(arg.kind == Kind::Null && !arg.bits)))
                    site.error(3, "invalid linked Decimal object argument");
                continue;
            }
            if (target.reader_copy() && (kind == Kind::ByteSpan || kind == Kind::CharSpan)) {
                if (!json || parent.linked || i || tags[i] != 0x15 || arg.kind != kind ||
                    arg.frame || arg.field || arg.high || arg.read_only || arg.list_span || arg.sql_present ||
                    (kind == Kind::CharSpan && arg.stack_backed)) site.error(3, "invalid JSON copy destination");
                const auto length = !arg.bits ? 0u : kind == Kind::CharSpan ? chars_.size(arg.bits) :
                                    arg.stack_backed ? blocks_.size(arg.bits) : bytes_.size(arg.bits);
                if (uint64_t{arg.index} + arg.count > length) site.error(3, "invalid JSON destination extent");
                continue;
            }
            if (kind == Kind::ByteSpan || kind == Kind::CharSpan) {
                const bool chars = kind == Kind::CharSpan;
                if (!rune || !target.rune_encoder() || arg.kind != target.rune_span_kind() || arg.kind != kind ||
                    i != (target.rune_writer() ? 1u : 0u) || tags[i] != 0x15 || arg.frame || arg.field ||
                    arg.read_only || arg.high || (chars && arg.stack_backed) || arg.list_span || arg.sql_present)
                    site.error(3, "invalid Rune destination span");
                if (parent.linked) {
                    const auto& span = parent.variables.at(1);
                    if (!parent.linked->rune_encoder() || span.bits != arg.bits || span.index != arg.index ||
                        span.count != arg.count || span.kind != kind || span.stack_backed != arg.stack_backed)
                        site.error(3, "invalid forwarded Rune span");
                }
                const auto length = !arg.bits ? 0u : chars ? chars_.size(arg.bits) :
                                    arg.stack_backed ? blocks_.size(arg.bits) : bytes_.size(arg.bits);
                if (uint64_t{arg.index} + arg.count > length) site.error(3, "invalid Rune span extent");
                continue;
            }
            if (signature.parameters[i] == linked_trim_pointer) {
                const bool single = parent.linked && parent.linked->trim_char_entry();
                const bool array = parent.linked && parent.linked->trim_array_entry();
                if ((!single && !array) || !target.trim_char_helper() || i || tags[i] != 0x0f ||
                    args.at(2).kind != Kind::I32 ||
                    (single ? (arg.count != 0 || args.at(2).bits != 1)
                            : (arg.count == 0 || arg.index != 0 || args.at(2).bits != arg.count)))
                    site.error(3, "invalid Trim character range");
                linked_trim_character(parent, arg, site);
                continue;
            }
            if (kind == Kind::CharAddress && target.rune_surrogates()) {
                if (!parent.linked || !i || i > 2 || tags[i] != 0x10 || arg.kind != kind ||
                    !(target.slots.out_parameters & (1u << i))) site.error(3, "invalid surrogate output");
                linked_rune_element(parent, arg, site);
                continue;
            }
            if (target.reader_text() && kind == Kind::ReadOnlyByteSpan) {
                if (!json || i || tags[i] != 0x15 || arg.kind != kind || arg.frame || arg.field ||
                    arg.high || arg.list_span || arg.sql_present ||
                    (target.reader_text_helper() || target.reader_escape()) != (parent.linked != nullptr))
                    site.error(3, "invalid JSON comparison input");
                if (parent.linked) {
                    const auto& span = parent.variables.at(1);
                    if (!parent.linked->reader_text() || parent.linked->reader_escape() ||
                        parent.linked->reader_text_helper() != target.reader_escape() ||
                        span.kind != kind || !span.read_only || span.bits != arg.bits || span.index != arg.index ||
                        span.count != arg.count || span.stack_backed != arg.stack_backed)
                        site.error(3, "invalid forwarded JSON comparison input");
                }
                const auto length = !arg.bits ? 0u : arg.stack_backed ? blocks_.size(arg.bits) : bytes_.size(arg.bits);
                if (uint64_t{arg.index} + arg.count > length) site.error(3, "invalid JSON comparison extent");
                arg.read_only = true;
                continue;
            }
            if ((target.utf8_input() || target.json_parse_integer()) && kind == Kind::ReadOnlyByteSpan) {
                const bool json_core = target.json_parse_integer();
                if (i != (json_core ? 1u : 0u) || tags[i] != 0x15 || arg.kind != kind ||
                    arg.frame || arg.field || arg.high || arg.list_span || arg.sql_present ||
                    (json_core && (!parent.linked || !parent.linked->reader_try_integer() || arg.stack_backed)))
                    site.error(3, "invalid parser input span");
                if (parent.linked && !json_core) {
                    const auto source = parent.linked->json_parse_integer() ? 1u : 0u;
                    const auto& span = parent.variables.at(source);
                    if ((!source && !parent.linked->utf8_parser()) || span.kind != kind || span.bits != arg.bits ||
                        span.index != arg.index || span.count != arg.count || span.stack_backed != arg.stack_backed)
                        site.error(3, "invalid forwarded parser input");
                }
                const auto length = !arg.bits ? 0u : arg.stack_backed ? blocks_.size(arg.bits) : bytes_.size(arg.bits);
                if (uint64_t{arg.index} + arg.count > length) site.error(3, "invalid parser extent");
                arg.read_only = true;
                continue;
            }
            if (rune && kind == Kind::ReadOnlyByteSpan) {
                if (!target.rune_decoder() || i || tags[i] != 0x15 || arg.kind != kind ||
                    arg.frame || arg.field || arg.high || arg.list_span || arg.sql_present)
                    site.error(3, "invalid UTF-8 decoder span");
                if (parent.linked) {
                    if (target.rune_last_utf8() || target.module != parent.linked->module ||
                        !linked_utf8_suffix(parent, arg)) site.error(3, "invalid forwarded UTF-8 suffix");
                    linked_utf8_outputs(parent, args, site);
                }
                const auto length = !arg.bits ? 0u : arg.stack_backed ? blocks_.size(arg.bits) : bytes_.size(arg.bits);
                if (uint64_t{arg.index} + arg.count > length) site.error(3, "invalid UTF-8 decoder extent");
                arg.read_only = true;
                continue;
            }
            if (formatter && kind == Kind::InvariantCulture) {
                if (i != 3 || tags[i] != 0x12 || arg.frame || arg.field || arg.high || arg.index || arg.count ||
                    arg.stack_backed || arg.list_span || arg.sql_present || arg.read_only ||
                    (arg.kind != kind && !(arg.kind == Kind::Null && !arg.bits)))
                    site.error(3, "invalid Rune format provider");
                continue;
            }
            if (kind == Kind::ReadOnlyCharSpan) {
                if (!rune || (formatter ? i != 2 : !target.rune_decoder() || i) || tags[i] != 0x15 ||
                    arg.kind != kind || arg.frame || arg.field || arg.high || arg.stack_backed ||
                    arg.list_span || arg.sql_present)
                    site.error(3, "invalid Rune UTF-16 input span");
                chars_.view(arg.bits, arg.index, arg.count, strings_);
                arg.read_only = true;
                continue;
            }
            if (kind == Kind::Rune) {
                if (!rune || tags[i] != 0x11 || !linked_rune_value(arg))
                    site.error(3, "invalid linked Rune argument");
                continue;
            }
            if (target.date_pair()) {
                if (parent.linked || i > 1 || tags[i] != 0x10 || arg.kind != kind)
                    site.error(3, "invalid date component argument");
                linked_date_output(parent, arg, i ? Kind::TimeOnly : Kind::DateOnly, site);
                continue;
            }
            if (kind == Kind::RuneAddress) {
                if (!rune || signature.instance || tags[i] != 0x10 || i >= 3 ||
                    !(target.slots.out_parameters & (uint32_t{1} << i)))
                    site.error(3, "invalid linked Rune borrow");
                if (!target.rune_decoder() || !parent.linked || !parent.linked->rune_last_utf8() ||
                    arg.frame != parent.id) linked_rune_output(parent, arg, site);
                continue;
            }
            if (!parent.linked && kind == Kind::LinkedU64Address) {
                if (target.slots.result != 11 || arg.kind != Kind::NativeAddress || arg.read_only ||
                    tags[i] != 0x10 || signature.instance)
                    site.error(3, "invalid linked UInt64 destination");
                // The verifier checked the declared storage element, including
                // signedness. Revalidate the live cell before lending it.
                arg.kind = kind;
                linked_argument(arg, kind, tags[i], site);
                continue;
            }
            if (kind == Kind::ExceptionDispatch) {
                if (signature.instance || tags[i] != 0x12) site.error(3, "invalid linked dispatch parameter");
                arg = linked_dispatch(arg, site);
                continue;
            }
            if (kind == Kind::Exception) {
                if (signature.instance && !initializer) site.error(3, "invalid linked exception argument");
                arg = linked_exception_value(arg, tags[i], site);
                continue;
            }
            if (kind == Kind::ByRef || kind == Kind::NativeAddress) {
                const bool wide = kind == Kind::NativeAddress;
                if ((signature.instance && !target.date_parts() &&
                     !(json && target.reader_try_integer() && !i && target.slots.out_parameters == 1) &&
                     !(i == 1 && (target.time_wrap() || (rune_reader && target.rune_encoder())))) ||
                    i >= 32 || tags[i] != 0x10 ||
                    (arg.kind != kind && !(arg.kind == Kind::SingleAddress &&
                        signature.parameters[i] == Type{Kind::NativeAddress, 12})) ||
                    (wide && !arg.frame &&
                        (!linked_float_address(signature.parameters[i]) || linked_core_module(*target.module))) ||
                    (!linked_numeric_address(signature.parameters[i]) &&
                     (!integer_closure(target) || !arg.frame ||
                      signature.parameters[i] != linked_integer_closure_address(target.arguments))))
                    site.error(3, "invalid linked numeric reference");
                const bool read_only = target.slots.readonly_parameters & (uint32_t{1} << i);
                if (arg.read_only && !read_only) site.error(3, "readonly linked numeric argument");
                if (linked_float_address(signature.parameters[i]))
                    linked_float_argument(arg, signature.parameters[i], read_only, site);
                else if (arg.frame && slot(arg, site).kind != (wide ? Kind::I64 : Kind::I32))
                    site.error(3, "invalid linked integer frame slot");
                // Narrow permissions on the callee's copy, never on aliases
                // retained by the caller. Forward the original storage ID.
                arg.read_only = read_only;
                continue;
            }
            // Nested helpers also receive invocation-owned strings, e.g. a null object name.
            if (kind == Kind::String && (parent.linked || rune || target.function.method->type == "System.String" ||
                ((target.string_guard() || target.range_check() || target.function.method->type == "System.Char" ||
                  target.function.method->type == "System.Globalization.CharUnicodeInfo") &&
                 valid_linked_internal(target)))) {
                // A string is a handle in this invocation's pool, never an integer slot
                // or an address into the suspended caller. Preserve a null argument.
                if ((signature.instance && !initializer) || tags[i] != 0x0e || arg.frame || arg.field || arg.high ||
                    arg.index || arg.count || arg.read_only || arg.stack_backed || arg.list_span || arg.sql_present ||
                    (arg.kind != Kind::String && !(arg.kind == Kind::Null && !arg.bits)))
                    site.error(3, "invalid linked string argument");
                if (arg.bits) strings_.text(arg.bits);
                arg.kind = Kind::String;
                continue;
            }
            if (kind == Kind::Int128Bits && target.time_static() && !target.wide_int_static()) {
                // Only duration-specific arithmetic requires a managed parent.
                // Comparisons pass through the shared wide argument check.
                if (!parent.linked) site.error(3, "invalid linked Int128 argument");
                linked_argument(arg, kind, tags[i], site);
                continue;
            }
            const bool date_slot = target.time_ctor() && tags[i] == 0x11 &&
                ((target.time_kind() == Kind::DateTime &&
                  (kind == Kind::I32 || target.time_argument(i + 1, signature.parameters[i]))) ||
                 (target.time_kind() == Kind::DateTimeOffset && i == 1 &&
                  kind == (target.offset_ticks_ctor() ? Kind::TimeSpan : Kind::DateTime)));
            if (date_slot || target.time_parameter() || target.time_comparer() ||
                target.time_with_kind() || target.clock_range() ||
                (target.monitor() && kind == Kind::TimeSpan) ||
                (target.time_wrap() && target.time_argument(i + 1, signature.parameters[i])) ||
                (target.time_static() && !target.wide_int_static() && tags[i] == 0x11)) {
                // Both bits and high belong to the numeric payload. Only the
                // child's ldarga can take a readonly address of this copy.
                if (tags[i] != 0x11 || arg.kind != kind || arg.frame || arg.field || arg.sql_present ||
                    arg.index || arg.count || arg.read_only || arg.stack_backed || arg.list_span)
                    site.error(3, "invalid linked time argument");
                if (target.local_comparer()) {
                    if (kind != Kind::Struct || values_.type(arg.bits) != local_comparer_owner(target.receiver) ||
                        target.arguments.enum_types.front().image != plan_.image)
                        site.error(3, "invalid local comparer value");
                    arg = load(arg);
                }
                continue;
            }
            if (kind == Kind::CancelToken && (helper || target.task_stream())) {
                if (parent.linked && target.async_flush() &&
                    (!parent.linked->async_flush() || parent.linked->task_override() ||
                     !target.task_override() || arg.bits || args.front().bits != parent.variables.front().bits))
                    site.error(3, "invalid asynchronous flush forwarding");
                if (parent.linked && target.async_copy_override() && parent.linked->async_copy() &&
                    (parent.linked->slots.parameters.back() == 8 ? arg.bits != 0 : arg.bits != parent.variables.at(2).bits))
                    site.error(3, "invalid asynchronous copy token");
                if (arg.kind != kind || tags[i] != 0x11 || arg.index || arg.frame || arg.field || arg.high ||
                    arg.stack_backed || arg.count || arg.read_only || arg.list_span || arg.sql_present ||
                    (arg.bits > 1 && arg.bits - 2 >= cancel_sources_.size()))
                    site.error(3, "invalid stream cancellation token");
                continue;
            }
            if ((!parent.linked && kind != Kind::IntPair && kind != Kind::ValueTuple &&
                 !linked_public_value(kind) && !linked_wrapped_float(kind) && !linked_wide_integer(kind)) ||
                (construct && !span_ctor && !wide_int_ctor && arg.frame != (kind == Kind::DecimalAddress ? parent.id : 0)))
                site.error(3, "invalid linked argument scope");
            if (parent.linked && signature.parameters[i] == linked_byte_span &&
                signature.result == linked_byte_reference && tags[i] == 0x15) {
                linked_table(arg, Kind::LinkedU32Span, site);
                if (linked_tables_[arg.bits - 1]->signature.result != linked_byte_handle)
                    site.error(3, "invalid byte span argument");
                continue;
            }
            if (linked_record_arity(tags[i]) && linked_record_type(tags[i]) != signature.parameters[i])
                site.error(3, "invalid linked record shape");
            // A verified internal enum argument keeps its valuetype tag. Its
            // Int32 stack value is neither a Decimal handle nor a public ABI.
            if (!parent.linked && target.stream_receiver() && tags[i] == 0x11) {
                if (i != 1 || kind != Kind::I32 || arg.kind != kind || target.function.method->name != "Seek" ||
                    !valid_linked_internal(target)) site.error(3, "invalid linked SeekOrigin argument");
                continue;
            }
            if (tags[i] == 0x11 && ((kind == Kind::I32 && (target.round_mode() || target.trim_helper())) ||
                (kind == Kind::TypeHandle && parent.linked && parent.linked->enum_error() &&
                 target.type_from_handle()))) {
                if (arg.kind != kind || arg.frame || arg.field || arg.stack_backed || arg.list_span ||
                    arg.index || arg.count || arg.high || arg.read_only || arg.sql_present ||
                    !valid_linked_internal(target))
                    site.error(3, "invalid linked named argument");
                continue;
            }
            if (parent.linked && tags[i] == 0x11 && kind == Kind::I32) {
                if (arg.kind != kind || signature.instance ||
                    (target.slots.result != 2 && !target.monitor() && !target.buffer_exception_helper() &&
                     target.function.method->type != "System.ThrowHelper") ||
                    !valid_linked_internal(target)) site.error(3, "invalid linked enum argument");
                continue;
            }
            linked_argument(arg, kind, tags[i], site);
            arg = linked_value(arg, tags[i]);
        }
        const auto id = ++sequence_;
        if (formatter || comparable) {
            // Rune is immutable and has no object references. Borrow the
            // frame-owned copy, never a raw address into the caller's box.
            const auto value = storage_.unbox(args.front().bits, Kind::Rune);
            args.front() = Value{1, Kind::RuneAddress, static_cast<uint32_t>(args.size()), id, true};
            args.push_back({static_cast<uint32_t>(value), Kind::Rune});
        } else if (construct && sync_ctor) {
            const auto handle = allocate_stream_wrapper(args.front().bits);
            args.insert(args.begin(), Value{handle, Kind::IoRecord});
        } else if (construct && initializer) {
            // Allocate only at newobj. Each direct initializer reuses this
            // identity, which stays private until the outer constructor returns.
            const auto* reason = exception_reason(target.function.method->type);
            if (!reason) site.error(3, "invalid linked exception type");
            const auto handle = exception_id(reason, site);
            exception_types_.at(handle - 1).arity = static_cast<unsigned>(args.size());
            args.insert(args.begin(), Value{handle, Kind::Exception});
        } else if (construct) {
            // Keep the zero-initialized result after the explicit arguments
            // and before the locals appended by push_frame. Only this can
            // address it. The suspended caller never sees a partial value.
            const auto index = static_cast<uint32_t>(args.size() + 1);
            args.insert(args.begin(), Value{1, receiver, index, id});
            args.push_back({0, reader_ctor ? Kind::JsonReader : state_ctor ? Kind::JsonState :
                            (span_ctor || record_ctor || rune_ctor || handle_ctor || wide_int_ctor) ? Kind::Void : Kind::Decimal});
            if (reader_ctor && tags.size() == 3) {
                json_reader_write_ = std::make_unique<JsonReaderWrite>();
                json_reader_write_->frame = id;
                json_reader_write_->slot = index;
            }
            if (state_ctor) {
                json_state_write_ = {};
                json_state_write_.frame = id;
            }
        }
        calls.push_back({{id, std::move(args), {}, &target.function}, &parent, &ins});
        auto& active = calls.back();
        active.frame.linked = &target;
        push_frame(active.frame, target.function);
#ifdef NOVACLR_BCL_AUDIT
        linked_record(active, "enter", 0);
#endif
    }

    // Foreign calls can recurse to the managed depth limit. Keep their
    // continuation, locals and exception flow off the host's native stack.
    void linked_call(Frame& parent, const Instruction& ins, Location site, const LinkedFunction& target) {
        std::deque<LinkedActivation> calls;
        struct Restore {
            std::vector<Frame*>& frames;
            FrameBlocks& blocks;
            const size_t initial;
            Execution& execution;
            void pop() {
                execution.rollback_acquisition(frames.back());
                blocks.release(frames.back()->id);
                frames.pop_back();
            }
            ~Restore() { while (frames.size() > initial) pop(); }
        } restore{frames_, blocks_, frames_.size(), *this};
        push_linked(calls, parent, ins, target);
        Raised pending{};
        while (!calls.empty()) {
            auto& active = calls.back();
            auto& frame = active.frame;
            const auto& fn = *frame.function;
            try {
                if (pending.id) {
                    active.pc = resume(frame, fn, frame.flow, {frame.index, 0, pending});
                    pending = {};
                }
                const LinkedFunction* child = nullptr;
                uint32_t next = 0;
                const auto result = run_slice(frame, fn, next, active.pc, child);
                if (next) site.error(3, "unexpected linked tail transfer");
                if (child) {
                    push_linked(calls, frame, fn.code.at(frame.index), *child);
                    continue;
                }
                if (frame.linked->exception_initializer()) {
                    if (active.instruction->op == 0x73) {
                        const auto self = linked_exception_value(frame.variables.front(), 0x12, site);
                        if (!self.bits || !exception_types_.at(self.bits - 1).hresult)
                            site.error(3, "uninitialized linked exception");
                        active.parent->stack.push_back(self);
                    }
                } else if (frame.linked->thread_handle_ctor()) {
                    const auto handle = frame.variables.at(2);
                    if (!thread_word(handle, Kind::I32, linked_thread_identity(*active.parent, site)))
                        site.error(3, "incomplete ThreadHandle constructor");
                    active.parent->stack.push_back(handle);
                } else if (frame.linked->thread_native()) {
                    if (!thread_word(result, Kind::I32, linked_thread_identity(frame, site)))
                        site.error(3, "invalid ThreadHandle result");
                    active.parent->stack.push_back(result);
                } else if (frame.linked->sync_initializer()) {
                    if (active.instruction->op == 0x73) {
                        const auto value = frame.variables.front();
                        if (!stream_argument(value) || !value.bits || !synchronized_instance(value.bits))
                            site.error(3, "incomplete synchronized stream constructor");
                        active.parent->stack.push_back(value);
                    }
                } else if (frame.linked->sync_factory()) {
                    if (!stream_argument(result) || !result.bits || !synchronized_instance(result.bits))
                        site.error(3, "invalid synchronized stream result");
                    active.parent->stack.push_back(result);
                } else if (frame.linked->string_handle_ctor()) {
                    const auto handle = frame.variables.at(2);
                    if (!string_pool_address(*active.parent, handle, true))
                        site.error(3, "incomplete string handle constructor");
                    active.parent->stack.push_back(handle);
                } else if (frame.linked->stream_snapshot()) {
                    const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
                    const auto count = fields.length - fields.origin;
                    if (result.kind != Kind::ByteArray || !result.bits || result.frame != frame.id ||
                        result.read_only || result.index || result.field || result.stack_backed || result.list_span ||
                        result.count || result.high || bytes_.size(result.bits) != count ||
                        (count && (result.bits == fields.buffer || frame.variables.at(2).bits != result.bits)))
                        site.error(3, "invalid linked stream snapshot");
                    active.parent->stack.push_back({result.bits, Kind::ByteArray});
                } else if (frame.linked->exposes_buffer()) {
                    // Only the original receiver's current array may leave this frame.
                    const auto stream = frame.variables.front().bits;
                    if (!memory_streams_.exposable(stream) || result.kind != Kind::ByteArray || !result.bits ||
                        result.bits != memory_streams_.memory_fields(stream).buffer || result.frame != frame.id ||
                        !result.read_only || result.index || result.field || result.stack_backed || result.list_span)
                        site.error(3, "invalid linked buffer publication");
                    active.parent->stack.push_back({result.bits, Kind::ByteArray});
                } else if (frame.linked->apm_worker()) {
                    stream_apm_return(*active.parent, frame, active.instruction, result, site);
                } else if (active.instruction->op == 0x73 || frame.linked->borrowed_element_ctor() ||
                    frame.linked->json_ctor() || frame.linked->reader_ctor() || frame.linked->time_ctor() ||
                    frame.linked->time_tuple_ctor() || frame.linked->rune_ctor() ||
                    frame.linked->wide_int_ctor() || frame.linked->wide_int_tuple_ctor() ||
                    frame.linked->wide_int_span_ctor()) {
                    const bool wide_ctor = frame.linked->wide_int_ctor() || frame.linked->wide_int_tuple_ctor() ||
                                           frame.linked->wide_int_span_ctor();
                    const bool record_ctor = frame.linked->time_receiver() || frame.linked->time_tuple_ctor() || wide_ctor;
                    auto value = frame.linked->reader_ctor() ? linked_reader_result(frame, site) :
                        frame.linked->json_ctor() ? linked_state_result(frame, site) :
                        record_ctor ? linked_record_destination(frame, frame.variables.front(), site) :
                        frame.linked->rune_ctor() ? linked_rune_destination(frame, frame.variables.front(), site) :
                        frame.linked->borrowed_span_ctor() ?
                        linked_span_destination(frame, frame.variables.front(), site) :
                        linked_decimal_destination(frame, frame.variables.front(), site);
                    // A public tuple construction need not be the caller's
                    // return type. Its own closed declaration selects storage.
                    const auto tuple = frame.linked->time_tuple_ctor()
                        ? linked_integer_tuple_tag(frame.linked->arguments.declaring) : 0;
                    const auto expected = frame.linked->wide_int_ctor() ? frame.linked->wide_int_kind() :
                        frame.linked->wide_int_tuple_ctor() ? Kind::NativePair :
                        frame.linked->wide_int_span_ctor() ? Kind::LinkedU32Span :
                        frame.linked->time_ctor() ? frame.linked->time_kind() :
                        tuple ? Kind::ValueTuple : active.parent->function->signature.result.kind;
                    if (tuple) check_linked_tuple(value, static_cast<uint8_t>(tuple), site);
                    const bool offset_ctor = frame.linked->time_ctor() && expected == Kind::DateTimeOffset;
                    const bool forward_offset = offset_ctor && active.parent->linked && active.instruction->op == 0x28;
                    if (offset_ctor) {
                        // A forwarding constructor owns the two private fields
                        // until its own return. Publish exactly once.
                        if (value.kind != Kind::Void || value.count != 3)
                            site.error(3, "incomplete linked offset constructor");
                        if (forward_offset) {
                            if (!active.parent->linked->offset_ticks_ctor() || frame.linked->offset_ticks_ctor())
                                site.error(3, "invalid offset constructor chain");
                        } else {
                            const auto data = uint64_t{value.bits} | (uint64_t{value.high} << 32);
                            value = Value::from(offsets_.publish({data, interp::signed_bits(value.index)}));
                        }
                    }
                    if (record_ctor && !forward_offset && value.kind != expected)
                        site.error(3, "incomplete linked record constructor");
                    if (frame.linked->wide_int_span_ctor() && !value.stack_backed)
                        site.error(3, "incomplete wide span constructor");
                    if (frame.linked->rune_ctor() && !linked_rune_value(value))
                        site.error(3, "incomplete Rune constructor");
                    if (frame.linked->borrowed_span_ctor() && value.kind != Kind::LinkedU32Span)
                        site.error(3, "incomplete span constructor");
                    if (frame.linked->borrowed_element_ctor()) {
                        const auto& source = frame.variables.at(1);
                        if (value.bits != source.bits || value.index != source.index ||
                            value.frame != source.frame ||
                            value.stack_backed != source.stack_backed || value.count > source.count)
                            site.error(3, "invalid linked element span result");
                        value.kind = frame.linked->borrow->view.kind;
                        value.read_only = !frame.linked->borrow->writable();
                        if (numeric_span_kind(value.kind)) value.high = frame.linked->borrow->tag;
                    }
                    if (active.instruction->op == 0x73) active.parent->stack.push_back(value);
                    else {
                        // Publish a completed value to the caller's writable
                        // local or the uninitialized this of a forwarding ctor.
                        const auto self = active.parent->pop();
                        const auto expected_addr = frame.linked->wide_int_ctor()
                            ? Kind::NativeAddress
                            : frame.linked->wide_int_span_ctor()
                            ? Kind::LinkedU32SpanAddress
                            : address_kind(forward_offset ? expected : value.kind);
                        if (self.kind != expected_addr ||
                            self.frame != active.parent->id || self.read_only)
                            site.error(3, "invalid linked value constructor receiver");
                        if (active.parent->linked && frame.linked->time_ctor() && !frame.linked->wide_int_ctor()) {
                            auto& output = linked_record_destination(*active.parent, self, site);
                            if (output.kind != Kind::Void || output.count)
                                site.error(3, "repeated linked constructor");
                            output = value;
                        } else slot(self, site) = value;
                    }
                } else if (fn.signature.result.kind == Kind::ValueTaskInt &&
                           (frame.linked->async_memory() || frame.linked->value_factory())) {
                    if (result.kind != Kind::ValueTaskInt || result.index != fn.signature.result.token ||
                        result.frame || result.field || result.count || result.stack_backed || result.read_only ||
                        result.list_span || result.sql_present || result.high > 1 ||
                        (result.high ? !result.bits || (!frame.linked->synchronized_buffer() &&
                                                        task_values_.get(result.bits).pending) :
                         frame.linked->value_factory() || (result.index ? result.bits != 0 :
                         result.bits > frame.variables.at(1).count)))
                        site.error(3, "invalid stream ValueTask result");
                    active.parent->stack.push_back(result);
                } else if (frame.linked->synchronized_flush() || frame.linked->flush_worker()) {
                    stream_work_return(*active.parent, frame, result, site);
                } else if ((frame.linked->task_stream() || frame.linked->task_helper()) &&
                           (fn.signature.result.kind == Kind::TaskValue || fn.signature.result.kind == Kind::CancelToken)) {
                    if (result.kind != fn.signature.result.kind || result.frame || result.index || result.field ||
                        result.high || result.count || result.stack_backed || result.read_only || result.list_span ||
                        (result.kind == Kind::TaskValue && (!result.bits ||
                         (!frame.linked->synchronized_buffer() && task_values_.get(result.bits).pending))))
                        site.error(3, "invalid stream completion");
                    active.parent->stack.push_back(result);
                } else if (frame.linked->current_thread() || frame.linked->current_thread(true)) {
                    check_current_thread(result, site, false);
                    active.parent->stack.push_back(result);
                } else if (fn.signature.result == Type{Kind::String} && frame.linked->slots.result == 14 &&
                           result.kind == Kind::Null) {
                    // IL ldnull has no declared type. Only a clean null can
                    // become the typed null string expected by the caller.
                    if (result.bits || result.high || result.frame || result.index || result.field || result.count ||
                        result.stack_backed || result.read_only || result.list_span || result.sql_present)
                        site.error(3, "invalid null string return");
                    active.parent->stack.push_back({0, Kind::String});
                } else if (fn.signature.result.kind == Kind::Exception) {
                    if (fn.signature.instance) site.error(3, "invalid linked exception return");
                    active.parent->stack.push_back(linked_exception_value(result, frame.linked->slots.result, site));
                } else if (fn.signature.result.kind == Kind::ExceptionDispatch) {
                    active.parent->stack.push_back(linked_dispatch(result, site));
                } else if (fn.signature.result.kind != Kind::Void) {
                    if (result.kind != fn.signature.result.kind) site.error(3, "invalid linked return");
                    if (linked_wide_integer(result.kind))
                        linked_argument(result, result.kind, frame.linked->slots.result, site);
                    if (result.kind == Kind::Rune && !linked_rune_value(result))
                        site.error(3, "invalid Rune return");
                    if (result.kind == Kind::ValueTuple)
                        check_linked_tuple(result, frame.linked->slots.result, site);
                    if (result.kind == Kind::IntPair) check_linked_pair(result, frame.linked->slots.result, site);
                    if (frame.linked->borrowed_span_slice()) {
                        active.parent->stack.push_back(linked_slice_result(frame, result, site));
                    } else if (frame.linked->borrowed_span_item()) {
                        const auto view = borrowed_span(*frame.linked, frame.variables.front(), site);
                        const auto stride = span_stride(view);
                        if (result.kind != Kind::LinkedU32Reference || !result.read_only ||
                            result.frame != view.frame || result.field ||
                            result.bits != view.bits || result.high != view.high || result.list_span != view.list_span ||
                            result.stack_backed != view.stack_backed || result.index < view.index ||
                            !result.count || result.count > view.count ||
                            result.index - view.index != uint64_t{view.count - result.count} * stride)
                            site.error(3, "invalid linked element result");
                        // Only a closed writable Span<T> can publish a writable
                        // address. All intermediate references remain readonly.
                        const auto& borrow = *frame.linked->borrow;
                        Value ref{result.bits, borrow.reference.kind, result.index, result.frame, !borrow.writable()};
                        ref.high = result.high;
                        if (ref.kind == Kind::NativeAddress && !result.frame) ref.field = wide_element_borrow;
                        if (ref.kind == Kind::SpanElementAddress) ref.high = borrow.reference.token;
                        ref.stack_backed = view.stack_backed;
                        ref.list_span = view.list_span;
                        active.parent->stack.push_back(ref);
                    } else if (frame.linked->wide_int_span() &&
                               (result.kind == Kind::LinkedU32Reference || result.kind == Kind::LinkedU32Span)) {
                        if (!result.stack_backed) site.error(3, "invalid wide span return");
                        active.parent->stack.push_back(result);
                    } else {
                        if (result.kind == Kind::LinkedU32Reference || result.kind == Kind::LinkedU32Span)
                            linked_table(result, result.kind, site);
                        active.parent->stack.push_back(linked_value(result, frame.linked->slots.result));
                    }
                }
                if (linked_acquisition_ && linked_acquisition_->frame == &frame) {
                    if (fn.signature.parameters.empty() || fn.signature.parameters.back().kind == Kind::ByRef ||
                        (fn.signature.result.kind != Kind::Void && !result.bits))
                        site.error(3, "missing Monitor publication");
                    // A Boolean returned to a forwarding Monitor overload is
                    // still private. Keep rollback active until that outer
                    // wrapper returns to its caller. A ref bool is published
                    // separately at the managed stind.i1.
                    if (active.parent->linked && active.parent->linked->monitor()) {
                        if (active.parent->linked->slots.result != 2 || frame.linked->slots.result != 2)
                            site.error(3, "invalid forwarded Monitor result");
                        linked_acquisition_->frame = active.parent;
                    } else {
                        linked_acquisition_.reset();
                    }
                }
#ifdef NOVACLR_BCL_AUDIT
                linked_record(active, "return", 0x20000u);
#endif
            } catch (Raised& fault) {
#ifdef NOVACLR_BCL_AUDIT
                linked_record(active, "unwind", 0x20001u);
#endif
                if (calls.size() == 1) {
                    if (!fault.error.caller_image) {
                        fault.error.caller_image = plan_.image;
                        fault.error.caller_token = site.token;
                        fault.error.caller_il = site.il;
                    }
                    throw;
                }
                pending = fault;
            }
            restore.pop();
            calls.pop_back();
        }
    }

    // Private scalar boxes live through nested interface calls and formatting.
    // Exception.ActualValue receives its own real managed box.
    struct ScalarBox {
        uint8_t tag;
        uint64_t bits;
        const Module* owner = nullptr;
        uint32_t token = 0;
    };
    std::map<const Module*, std::map<uint32_t, EnumInfo>> linked_enum_names_;
    std::vector<ScalarBox> linked_boxes_;
    uint32_t linked_box_count_ = 0;

    ScalarBox linked_box(Value object, Location site) const {
        if (object.kind == Kind::Object && !object.index && object.bits) {
            if (storage_.boxed(object.bits))
                return {8, static_cast<uint32_t>(storage_.unbox(object.bits))};
            if (storage_.boxed(object.bits, Kind::I64))
                return {10, storage_.unbox_i64(object.bits, Kind::I64)};
        }
        if (object.kind != Kind::Object || object.index != boxed_payload ||
            !object.bits || object.bits > linked_boxes_.size())
            site.error(3, "invalid linked scalar box");
        return linked_boxes_[object.bits - 1];
    }

    ScalarBox linked_format_argument(Value value, Location site) {
        if (value.index == boxed_payload) return linked_box(value, site);
        if (value.kind != Kind::Object || value.index || !value.bits || !storage_.boxed(value.bits))
            site.error(3, "invalid linked resource argument");
        return {8, static_cast<uint32_t>(storage_.unbox(value.bits))};
    }

    // Settings are immutable pool entries. A stfld publishes a new entry
    // only to the borrowed slot, leaving all by-value copies untouched.
    void linked_json_store(Frame& frame, LinkedField field, Location site) {
        const auto value = frame.pop();
        const auto address = frame.pop();
        const auto& self = frame.variables.at(0);
        if (value.kind != Kind::I32 || address.read_only || self.read_only ||
            address.kind != Kind::JsonReadSettingsAddress || address.kind != self.kind ||
            !address.frame || address.frame != self.frame || address.index != self.index || address.field != self.field)
            site.error(3, "invalid JSON settings destination");
        const auto prior = linked_json_slot(address, site);
        if (prior.kind != Kind::JsonReadSettings) site.error(3, "invalid JSON settings slot");
        auto copy = json_readers_.settings(prior.bits);
        if (field == LinkedField::JsonTrailing) copy.trailing = value.bits != 0;
        else if (field == LinkedField::JsonMultiple) copy.multiple = value.bits != 0;
        else if (field == LinkedField::JsonMaxDepth) copy.depth = value.bits;
        else site.error(3, "invalid JSON settings field");
        const Value next{json_readers_.snapshot(copy), Kind::JsonReadSettings};
        if (address.field) linked_json_slot(address, site) = next;
        else write(address, next, site);
    }

    void linked_json_load(Frame& frame, LinkedField field, Location site) {
        if (field == LinkedField::StringEmpty) {
            frame.stack.push_back({strings_.symbol(u""), Kind::String});
            return;
        }
        const auto address = frame.pop();
        const auto& self = frame.variables.at(0);
        if (!address.read_only || address.kind != self.kind || address.frame != self.frame ||
            address.index != self.index || address.field != self.field || !address.frame)
            site.error(3, "invalid JSON field borrow");
        // A reader lends its immutable options snapshot to the linked
        // getter. The constructor's writable staging slot remains separate.
        const bool options = address.kind == Kind::JsonReadSettingsAddress &&
            address.field == static_cast<uint32_t>(LinkedField::JsonStateOptions) &&
            (!json_reader_write_ || address.frame != json_reader_write_->frame);
        if (options && slot(address, site).kind != Kind::JsonReader) site.error(3, "invalid JSON options owner");
        const auto source = options ? Value{json_readers_.state(slot(address, site).bits).settings, Kind::JsonReadSettings}
                                    : linked_json_slot(address, site);
        if (address.kind == Kind::JsonStateAddress) {
            if (source.kind != Kind::JsonState || field != LinkedField::JsonOptions)
                site.error(3, "invalid JSON state field");
            frame.stack.push_back({json_readers_.state(source.bits).settings, Kind::JsonReadSettings});
            return;
        }
        if (address.kind == Kind::JsonReadSettingsAddress) {
            if (source.kind != Kind::JsonReadSettings) site.error(3, "invalid JSON settings field");
            const auto settings = json_readers_.settings(source.bits);
            switch (field) {
            case LinkedField::JsonMaxDepth: frame.stack.push_back({settings.depth}); break;
            case LinkedField::JsonComments: frame.stack.push_back({settings.comments}); break;
            case LinkedField::JsonTrailing: frame.stack.push_back(Value::number(settings.trailing)); break;
            case LinkedField::JsonMultiple: frame.stack.push_back(Value::number(settings.multiple)); break;
            default: site.error(3, "unknown JSON settings field");
            }
            return;
        }
        if (field == LinkedField::JsonTextValue) {
            if (source.kind != Kind::JsonText || address.kind != Kind::JsonTextAddress)
                site.error(3, "invalid JSON text field");
            if (source.bits) strings_.text(source.bits);
            frame.stack.push_back({source.bits, Kind::String});
            return;
        }
        if (source.kind != Kind::JsonReader || address.kind != Kind::JsonReaderAddress)
            site.error(3, "invalid JSON reader field");
        const auto state = json_readers_.state(source.bits);
        if (frame.linked->json_capture()) {
            if (field == LinkedField::JsonStateToken)
                frame.stack.push_back({json_readers_.current(state).kind});
            else if (field == LinkedField::JsonStateOptions)
                frame.stack.push_back({state.settings, Kind::JsonReadSettings});
            else if (json_part_index(field) < json_part_count && json_part_type(field).kind == Kind::LinkedJsonPart)
                frame.stack.push_back({source.bits, Kind::LinkedJsonPart, static_cast<uint32_t>(field)});
            else site.error(3, "unexpected JSON continuation field");
            return;
        }
        switch (field) {
        case LinkedField::JsonToken:
            frame.stack.push_back({json_readers_.current(state).kind});
            break;
        case LinkedField::JsonFinal:
            frame.stack.push_back(Value::number(json_readers_.block(state).final));
            break;
        case LinkedField::JsonSequence:
            frame.stack.push_back(Value::number(json_readers_.current(state).has_value_sequence));
            break;
        case LinkedField::JsonEscaped:
            frame.stack.push_back(Value::number(state.value_escaped));
            break;
        case LinkedField::JsonStart:
            frame.stack.push_back(Value::from({Kind::I64, state.start}));
            break;
        case LinkedField::JsonConsumed:
            frame.stack.push_back({state.consumed});
            break;
        case LinkedField::JsonTotal:
            frame.stack.push_back(Value::from({Kind::I64, state.consumed_before_segment}));
            break;
        default: site.error(3, "unknown JSON field");
        }
    }

    void linked_read_bytes(Frame& frame, uint32_t width, Location site, bool sign_extend = false) {
        const auto address = frame.pop();
        linked_table(address, Kind::LinkedU32Reference, site);
        uint32_t result = 0;
        if (!linked_byte_read(*linked_tables_[address.bits - 1], address.count, address.index, width, result))
            site.error(3, "invalid linked byte read");
        if (sign_extend && (result & 0x8000u)) result |= 0xffff0000u;
        frame.stack.push_back({result});
    }

    // Only verified InternalCalls reach these operations. A ModF output is
    // the owning frame's first argument, never a materialized native pointer.
    void linked_floating_service(Frame& frame, const LinkedEdge& edge, Location site) {
        const bool split = edge.kind == LinkedKind::ModF;
        const auto address = split ? frame.pop() : Value{};
        const auto input = frame.pop();
        const auto kind = edge.signature.result.kind;
        if (input.kind != kind || (kind != Kind::F32 && kind != Kind::F64) ||
            (split && (address.kind != Kind::NativeAddress || address.frame != frame.id ||
                       address.bits != 1 || address.index || address.read_only || address.field ||
                       address.high || address.count || address.stack_backed || address.list_span ||
                       frame.variables.at(0).kind != kind)))
            site.error(3, "invalid floating service arguments");
        const auto evaluate = [&](auto value, auto bits) {
            static_assert(sizeof(value) == sizeof(bits));
            std::memcpy(&value, &bits, sizeof(value));
            const auto pack = [&](auto number) {
                static_assert(sizeof(number) == sizeof(bits));
                std::memcpy(&bits, &number, sizeof(bits));
                return Value::from({kind, bits});
            };
            // Windows modf may copy a signaling NaN unchanged to the integer
            // output. Quiet it at the arithmetic boundary, preserving its sign
            // and payload. Round's early returns never cross this boundary.
            if (std::isnan(value)) value += value;
            if (split) {
                decltype(value) whole{};
                const auto part = std::modf(value, &whole);
                frame.variables[0] = pack(whole);
                frame.stack.push_back(pack(part));
            } else {
                frame.stack.push_back(pack(edge.kind == LinkedKind::Floor ? std::floor(value) : std::ceil(value)));
            }
        };
        if (kind == Kind::F32) evaluate(0.0f, input.bits);
        else evaluate(0.0, input.numeric().bits);
    }

    void linked_value_dispatch(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (!frame.linked || !frame.linked->local_comparer() ||
            !valid_linked_internal_call(*frame.linked, ins, edge) ||
            frame.linked->arguments.enum_types.front().image != plan_.image)
            site.error(3, "invalid local comparer dispatch");
        const auto owner = local_comparer_owner(frame.linked->receiver);
        const auto token = edge.data.front();
        const auto& fn = plan_.methods.at(token);
        auto args = frame.take(edge.signature.parameters.size() + 1);
        const auto receiver = args.front();
        if (fn.origin || fn.owner != owner || fn.method->token != token ||
            !indirect::equal(fn.signature, edge.signature) || receiver.kind != Kind::StructAddress ||
            receiver.frame != frame.id || receiver.index != 1 || receiver.field || receiver.read_only ||
            receiver.bits != frame.variables.at(1).bits || values_.type(receiver.bits) != owner)
            site.error(3, "invalid local comparer receiver");
        // ldarg already copied the right operand through the ordinary value
        // pool. Only this is an alias, to the wrapper's private left operand.
        args.front() = {receiver.bits, Kind::StructAddress};
        if (args.size() == 2) {
            if (args.back().kind != Kind::Struct || values_.type(args.back().bits) != owner ||
                args.back().bits == receiver.bits || args.back().bits == frame.variables.at(2).bits)
                site.error(3, "invalid local comparer operand");
        }
        const auto result = enter(token, std::move(args), site);
        if (result.kind != Kind::I32) site.error(3, "invalid local comparer result");
        frame.stack.push_back(result);
    }

    // Only bits cross the invocation boundary. Until the initializer
    // returns, even a completed stsfld is visible solely in its own frame.
    struct WideWrites {
        const LinkedFunction* initializer;
        std::map<uint32_t, DecimalValues::Bits> fields;
    };
    WideWrites* wide_writes_ = nullptr;

    // The value constructors can throw a range error carrying an Int32.
    // Preserve its public payload by value. Foreign exception identities
    // and exception objects are reconstituted separately in each invocation.
    void wide_failure(ArrayStatics::WideFields& state, const Function& init, const Raised& fault) {
        auto saved = std::make_shared<InitializationFailure>();
        saved->error = {6, fault.error.token, fault.error.il_offset, "System.TypeInitializationException", init.origin};
        const auto& error = exception_types_.at(fault.id - 1);
        if (error.type || error.inner || !error.children.empty() || !error.data.empty() ||
            (error.actual.bits && (error.actual.kind != Kind::Object || !storage_.boxed(error.actual.bits)))) {
            saved->error.status = 5;
            saved->error.reason = "unsupported linked initializer payload";
        } else {
            InitializationFailure::Cause cause{std::string(error.reason), 0, error.arity, error.hresult, {}, {}};
            cause.initializer_key = (uint64_t{init.owner} << 32) | 1;
            saved->origin = std::make_shared<const InitializationFailure::Origin>();
            cause.identity = {saved->origin, cause.initializer_key};
            if (error.parameter) cause.parameter = strings_.text(error.parameter);
            if (error.message) cause.message = strings_.text(error.message);
            if (error.original) cause.original = strings_.text(error.original);
            if (error.actual.bits) cause.actual_box = storage_.unbox(error.actual.bits);
            saved->causes.push_back(std::move(cause));
        }
        state.failure = std::move(saved);
    }

    [[noreturn]] void wide_rethrow(const InitializationFailure& failure, const Function& init,
                                   Location site, uint32_t inner = 0) {
        const auto& error = failure.error;
        if (error.status != 6) throw error;
        const auto current = initializer_origins_.find({failure.origin, init.owner});
        if (current != initializer_origins_.end()) throw Raised{error, current->second};
        if (!inner) {
            inner = initializer_cause(failure, site, InitializerSource::Registered);
            const auto actual = failure.causes.front().actual_box;
            if (actual) exception_types_.at(inner - 1).actual = {storage_.box(*actual), Kind::Object};
        } else {
            const auto& identity = failure.causes.front().identity;
            exception_types_.at(inner - 1).initializer_identity = identity;
            initializer_origins_.emplace(identity, inner);
        }
        // The original cause must obey the same defining-image boundary
        // as its materialized copy on a later invocation.
        exception_types_.at(inner - 1).imported_initializer = true;
        const auto name = domain_metadata_string(strings_, init.method->type);
        throw Raised{error, initializer_wrapper(init.owner, failure, inner, name, site, true)};
    }

    void linked_wide_field(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (!state_.arrays || !plan_.dependencies || !frame.function->origin ||
            !plan_.dependencies->contains_image(*frame.function->origin))
            site.error(3, "unbound linked static owner");
        if (ins.op == 0x80) {
            if (edge.target || edge.kind != LinkedKind::StoreField ||
                !wide_writes_ || frame.linked != wide_writes_->initializer)
                site.error(3, "invalid linked static write");
            const auto value = frame.pop();
            if (value.kind != Kind::Decimal || value.field || value.frame || value.index || value.high ||
                value.count || value.read_only || value.stack_backed || value.list_span ||
                !wide_writes_->fields.emplace(ins.operand, decimals_.get(value.bits)).second)
                site.error(3, "invalid linked static value");
            return;
        }
        if (ins.op != 0x7e || edge.kind != LinkedKind::LoadField || !edge.target || wide_writes_ ||
            edge.target->module != frame.linked->module || edge.target->function.owner != frame.function->owner ||
            edge.target->function.method->name != ".cctor")
            site.error(3, "invalid linked static read");
        const auto& init = edge.target->function;
        auto& storage = state_.arrays->wide_fields(*init.origin, init.owner);
        if (storage.failure) wide_rethrow(*storage.failure, init, site);
        if (storage.values.empty()) {
            WideWrites pending{edge.target, {}};
            struct Reset {
                WideWrites*& writes;
                ~Reset() { writes = nullptr; }
            } reset{wide_writes_};
            wide_writes_ = &pending;
            try {
                linked_call(frame, ins, site, *edge.target);
            } catch (const Raised& fault) {
                wide_failure(storage, init, fault);
                wide_rethrow(*storage.failure, init, site, fault.id);
            }
            if (!pending.fields.count(ins.operand)) site.error(3, "missing linked static write");
            storage.values.swap(pending.fields);
        }
        const auto field = storage.values.find(ins.operand);
        if (field == storage.values.end()) site.error(3, "missing linked static value");
        frame.stack.push_back(Value::from(decimals_.from_bits(field->second)));
    }

    void run_internal_substring(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        const auto& body = *frame.linked;
        if (!valid_string_slice_edge(body, ins, edge)) site.error(3, "invalid substring call");
        if (frames_.size() >= depth_) site.error(7, "substring call depth limit");
        const auto& graph = *body.bindings->internal_substring(*body.module, ins.operand);
        const auto length = frame.pop();
        const auto start = frame.pop();
        const auto text = frame.pop();
        if (length.kind != Kind::I32 || start.kind != Kind::I32 || text.kind != Kind::String ||
            !text.bits || text.bits != frame.variables.front().bits || text.frame || text.field || text.index ||
            text.count || text.high || text.read_only || text.stack_backed || text.list_span || text.sql_present)
            site.error(3, "invalid internal substring arguments");
        LinkedInternalSubstring::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        LinkedInternalSubstring::Trace captured;
        events = &captured;
        const auto& image = body.module->image;
        linked_event(frame, ins, image, graph.target(), "enter");
        const auto finish = [&](const char* outcome) {
            const auto* digest = image.sha256.data();
            for (size_t i = 0; i < captured.used; ++i) {
                const auto& event = captured.at(i);
                priority_linked(digest, event.caller->token, event.site->il, event.site->operand,
                                digest, event.callee->token, event.callee->type.c_str(),
                                event.callee->name.c_str(), event.event);
            }
            linked_event(frame, ins, image, graph.target(), outcome);
        };
        try {
#endif
            const auto id = graph.run(strings_, text.bits, start.bits, length.bits, remaining_,
                                      depth_ - static_cast<uint32_t>(frames_.size()), events);
            frame.stack.push_back({id, Kind::String});
#ifdef NOVACLR_BCL_AUDIT
        } catch (...) {
            finish("unwind");
            throw;
        }
        finish("return");
#endif
    }

    void run_default_comparer(Frame& frame, [[maybe_unused]] const Instruction& ins, Location site,
                              const LinkedTimeDefault* getter, const Value& receiver,
                              const std::vector<uint64_t>& inputs,
                              const LinkedTimeDefault::OptionalValues& optional) {
        const auto nullable = nullable_order_tag(getter->type());
        const bool operation = getter->scalar_operation();
        // As for the existing Int32 singleton references, zero is null.
        const auto identity = getter->type().token + 1u;
        // Share the defining context's immutable framework fields. These
        // sealed, fieldless comparers have no outgoing heap references.
        if (!state_.arrays) site.error(3, "missing comparer static scope");
        auto& stored = state_.arrays->field(getter->field_image(), getter->field_key());
        if (stored.id && (stored.kind != Kind::IntComparer || stored.id != identity))
            site.error(3, "inconsistent comparer static reference");
        // Existing ordered collections can supply the exact Int32
        // singleton through their interface getter before this context
        // has called Comparer<int>.Default. Do not mark its field initialized.
        const bool collection_order = getter->type() == Type{Kind::IntComparer} &&
                                      plan_.overrides.count(ins.operand);
        if (operation && ((!stored.id && !collection_order) || receiver.kind != Kind::IntComparer ||
                          receiver.bits != identity))
            site.error(3, "invalid scalar comparer receiver");
        LinkedTimeDefault::Trace* events = nullptr;
#ifdef NOVACLR_BCL_AUDIT
        LinkedTimeDefault::Trace trace;
        events = &trace;
        linked_event(frame, ins, getter->image(), getter->getter(), "enter");
#endif
        try {
            const auto depth = depth_ - static_cast<uint32_t>(frames_.size());
            if (operation && nullable) {
                // The original nullable override loads Comparer<U>.Default
                // only on its two-present path. Share that exact closed field.
                const auto initialize = [&](const LinkedTimeDefault& inner, uint32_t available) {
                    if (integer_order_tag(inner.type()) != nullable || &inner.image() != &getter->image())
                        site.error(3, "invalid nullable comparer dependency");
                    const auto id = inner.type().token + 1u;
                    auto& field = state_.arrays->field(inner.field_image(), inner.field_key());
                    if (field.id && (field.kind != Kind::IntComparer || field.id != id))
                        site.error(3, "inconsistent nullable payload comparer");
                    inner.invoke(plan_, field.id != 0, remaining_, available, events);
                    field.kind = Kind::IntComparer;
                    field.id = id;
                };
                const auto result = getter->apply_nullable(plan_, optional, initialize, remaining_, depth, events);
                frame.stack.push_back(Value::number(interp::signed_bits(result)));
            } else if (operation) {
                const auto result = getter->apply_scalar(plan_, inputs, remaining_, depth, events);
                frame.stack.push_back(Value::number(interp::signed_bits(result)));
            } else {
                getter->invoke(plan_, stored.id != 0, remaining_, depth, events);
                stored.kind = Kind::IntComparer;
                stored.id = identity;
                frame.stack.push_back({stored.id, stored.kind});
            }
        } catch (const metadata::ParseError& error) {
#ifdef NOVACLR_BCL_AUDIT
            linked_event(frame, ins, getter->image(), getter->getter(), "unwind");
#endif
            site.error(error.status, error.reason);
        }
#ifdef NOVACLR_BCL_AUDIT
        const auto* digest = getter->image().sha256.data();
        for (const auto& event : trace)
            priority_linked(digest, event.caller->token, event.site->il, event.site->operand,
                digest, event.callee->token, event.callee->type.c_str(), event.callee->name.c_str(), event.kind);
        linked_event(frame, ins, getter->image(), getter->getter(), "return");
        if (!frame.linked)
            priority_trace(getter->getter().type.c_str(), getter->getter().name.c_str(),
                           frame.function->method->token, ins.il, 0x20000u, getter->getter().token);
#endif
    }

    void range_comparer_call(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (!frame.linked || !frame.linked->equality_guard() || !frame.function->origin ||
            !plan_.dependencies || !valid_linked_internal_call(*frame.linked, ins, edge))
            site.error(3, "invalid range comparer call");
        if (frames_.size() >= depth_) site.error(7, "range comparer call depth");
        const auto& image = *frame.function->origin;
        const auto* program = plan_.dependencies->range_comparer(image, ins.operand, edge.element);
        if (!program || &program->image() != &image || &program->field_image() != &image ||
            program->type() != TimeComparerRequest::integer_equality(edge.element) ||
            program->scalar_operation() != edge.signature.instance ||
            !indirect::equal(program->call(ins.operand).signature, edge.signature))
            site.error(3, "invalid closed range comparer");
        std::vector<uint64_t> inputs;
        Value receiver;
        if (edge.signature.instance) {
            for (const auto& value : frame.take(edge.signature.parameters.size())) {
                if (value.kind != edge.signature.parameters[inputs.size()].kind || value.frame || value.field)
                    site.error(3, "invalid range operand");
                inputs.push_back(value.numeric().bits);
            }
            receiver = frame.pop();
            if (receiver.frame || receiver.field) site.error(3, "invalid range comparer receiver");
        }
        run_default_comparer(frame, ins, site, program, receiver, inputs, {});
    }

    void linked_step(Frame& frame, const Instruction& ins, const LinkedEdge& edge, Location site) {
        if (edge.kind == LinkedKind::RangeComparer) return range_comparer_call(frame, ins, edge, site);
        if (edge.kind == LinkedKind::ConstrainedValue) return linked_value_dispatch(frame, ins, edge, site);
        if (edge.field == LinkedField::DecimalStatic) return linked_wide_field(frame, ins, edge, site);
        if (edge.field == LinkedField::HashSeed) return linked_hash_seed(frame, ins, edge, site);
        const bool setter = frame.linked->reader_writer() && (!json_reader_write_ ||
            frame.variables.front().frame != json_reader_write_->frame);
        if (edge.kind == LinkedKind::UnsupportedBranch && frame.linked->reader_string())
            site.error(5, "unsupported JSON string sequence");
        if (edge.kind == LinkedKind::UnsupportedBranch && frame.linked->reader_try_integer())
            site.error(5, "unsupported JSON numeric sequence");
        if (edge.kind == LinkedKind::UnsupportedBranch && frame.linked->reader_text_helper())
            site.error(5, "unsupported JSON text sequence");
        if (edge.kind == LinkedKind::UnsupportedBranch && frame.linked->synchronized_buffer())
            site.error(5, "unsupported non-array stream memory");
        if (edge.kind == LinkedKind::StreamApm) return run_stream_apm(frame, ins, edge, site);
        if (edge.kind == LinkedKind::JsonSpanCall) {
            if (!valid_linked_internal_call(*frame.linked, ins, edge))
                site.error(3, "invalid JSON comparison call");
            const auto* graph = frame.linked->scope.linked_calls.at(ins.operand)->span_order();
            return span_order_call(frame, ins, site, *graph);
        }
        if ((frame.linked->reader_iteration() || setter) && !edge.target && !edge.service)
            return json_iteration_access(frame, ins, edge, site);
        if (edge.kind == LinkedKind::StreamWork && (!edge.target || ins.op == 0xfe06))
            return run_stream_work(frame, ins, edge, site);
        if (edge.kind == LinkedKind::StreamMemory) return run_stream_memory(frame, ins, edge, site);
        if (edge.kind == LinkedKind::StringSlice) return run_internal_substring(frame, ins, edge, site);
        if (edge.kind == LinkedKind::StreamArray) return run_stream_array(frame, ins, site);
        if (edge.kind == LinkedKind::StreamSpan) return run_stream_span(frame, ins, site);
        if (frame.linked->json_ctor()) return linked_state_write(frame, ins, edge, site);
        if (frame.linked->json_span_empty()) return linked_span_local(frame, ins, site);
        if (!edge.target && (frame.linked->reader_ctor() || frame.linked->reader_writer()))
            return linked_reader_field(frame, ins, edge, site);
        // run_slice schedules ordinary children iteratively. A filter runs
        // during first-pass search, with the throwing chain still suspended.
        if (edge.target) {
            if (!interrupted_ || (ins.op != 0x28 && ins.op != 0x6f && ins.op != 0x73))
                site.error(3, "unexpected linked child");
            linked_call(frame, ins, site, *edge.target);
            return;
        }
        uint32_t spins = 0;
        if (edge.kind == LinkedKind::ThreadSpin) {
            const auto iterations = frame.pop();
            if (iterations.kind != Kind::I32) site.error(3, "invalid thread spin count");
            // Negative counts, including Int32.MinValue, consume only the
            // original IL. Refuse oversized requests before the first pause.
            if (iterations.integer() > 0) spins = iterations.bits;
            if (spins > remaining_ || spins > interp::Options{}.budget)
                site.error(7, "thread spin budget");
        }
        if (edge.kind == LinkedKind::ThreadSleep) {
            // Thread.Sleep's IL has already checked the lower bound. A
            // blocking wait needs interruption and scheduler cooperation.
            const auto timeout = frame.pop();
            if (timeout.kind != Kind::I32) site.error(3, "invalid thread sleep duration");
            if (timeout.bits) site.error(5, "blocking Thread.Sleep requires a scheduler");
        }
#ifdef NOVACLR_BCL_AUDIT
        if (edge.service) {
            const auto* origin = frame.function->origin;
            if (edge.kind == LinkedKind::ByteElementOffset) {
                const auto helper = linked_byte_helper(*frame.linked, ins);
                if (!helper.image || helper.method != edge.service) site.error(3, "invalid byte helper origin");
                origin = helper.image;
            } else if (frame.linked->json_error_helper()) {
                const auto helper = linked_json_helper(*frame.linked, ins);
                if (!helper.image || helper.method != edge.service) site.error(3, "invalid JSON helper origin");
                origin = helper.image;
            }
            linked_event(frame, ins, *origin, *edge.service, "service");
        }
#else
        (void)ins;
#endif
        switch (edge.kind) {
        case LinkedKind::TaskField: case LinkedKind::TaskService: case LinkedKind::TaskInitialize:
            return run_stream_task(frame, ins, edge, site);
        case LinkedKind::SkipInitialization:
        case LinkedKind::ReinterpretUnsigned: {
            const auto value = frame.pop();
            if (!frame.linked->utf8_input() || value.read_only ||
                !valid_linked_internal_call(*frame.linked, ins, edge) ||
                value.kind != edge.signature.parameters.at(0).kind ||
                (value.kind == Kind::NativeAddress && (!value.frame || slot(value, site).kind != Kind::I64)))
                site.error(3, "invalid parser reference operation");
            if (edge.kind == LinkedKind::ReinterpretUnsigned) frame.stack.push_back(value);
            return;
        }
        case LinkedKind::JsonStringValue:
            return json_string_value(frame, ins, edge, site);
        case LinkedKind::JsonCopyValue:
            return json_copy_value(frame, ins, edge, site);
        case LinkedKind::JsonEscapedText:
            return json_escaped_text(frame, ins, edge, site);
        case LinkedKind::JsonReadFailure: {
            const auto args = frame.take(4);
            const auto& self = frame.variables.front();
            if (!frame.linked->reader_thrower() || !edge.exception || args.front().kind != Kind::JsonReaderAddress ||
                !args.front().read_only || args.front().field || args.front().frame != self.frame ||
                args.front().index != self.index || args[1].kind != Kind::I32 || args[2].kind != Kind::I32 ||
                args[3].kind != Kind::ReadOnlyByteSpan || args[3].bits || args[3].count)
                site.error(3, "invalid JSON error factory request");
            // Reuse the scanner's current exception representation. The
            // verified ThrowHelper body owns the actual throw instruction.
            frame.stack.push_back({exception_id(edge.exception, site), Kind::Exception});
            return;
        }
        case LinkedKind::JsonAdvance:
            return json_token_service(frame, ins, edge, site);
        case LinkedKind::TypeLiteral:
            frame.stack.push_back({ins.operand, Kind::TypeHandle});
            return;
        case LinkedKind::StreamInstance: {
            const auto destination = frame.pop();
            if (frame.linked->sync_factory()) {
                if (ins.op != 0x75 || !stream_argument(destination) || !destination.bits ||
                    destination.bits != frame.variables.front().bits)
                    site.error(3, "invalid synchronized stream type test");
                const bool match = synchronized_instance(destination.bits);
                frame.stack.push_back({match ? destination.bits : 0u, Kind::IoRecord});
                return;
            }
            if (!frame.linked->async_copy_override() || ins.op != 0x75 ||
                ins.operand != frame.function->owner || destination.bits != frame.variables.at(1).bits ||
                destination.frame || destination.field || destination.stack_backed ||
                (destination.kind != Kind::IoRecord && !(destination.kind == Kind::Null && !destination.bits)))
                site.error(3, "invalid stream instance test");
            const bool match = destination.bits && memory_streams_.is_memory_instance(destination.bits);
            frame.stack.push_back({match ? destination.bits : 0u, Kind::IoRecord});
            return;
        }
        case LinkedKind::ObjectType: {
            const auto stream = frame.pop();
            site.nonnull(stream);
            const bool sink = frame.linked->copy_validator() && frame.linked->stream_route == StreamRoute::NullSink;
            if (stream.kind != Kind::IoRecord ||
                !(sink ? memory_streams_.is_null_instance(stream.bits) : memory_streams_.is_memory_instance(stream.bits)) ||
                edge.data.size() != 1 || stream.bits != frame.variables.at(0).bits)
                site.error(3, "invalid linked exact type receiver");
            frame.stack.push_back({edge.data.front(), Kind::RuntimeType});
            return;
        }
        case LinkedKind::TypeFromHandle:
        case LinkedKind::RuntimeTypeCast:
        case LinkedKind::TypeName: {
            const auto value = frame.pop();
            const auto kind = edge.kind == LinkedKind::TypeFromHandle ? Kind::TypeHandle : Kind::RuntimeType;
            const auto& module = *frame.linked->module;
            if (value.kind != kind || value.bits >> 24 != 2 || !module.classes.count(value.bits))
                site.error(3, "invalid linked type identity");
            if (edge.kind == LinkedKind::TypeName) {
                if (frame.linked->enum_error()) {
                    const auto& owner = frame.linked->enum_slots.at(0).definition;
                    if (owner.token != value.bits || owner.image != frame.function->origin)
                        site.error(3, "invalid enum type name source");
                }
                const auto name = module.tables.string(module.tables.get(2, value.bits & 0xffffffu, 1));
                frame.stack.push_back({domain_metadata_string(strings_, name), Kind::String});
            } else {
                frame.stack.push_back({value.bits, Kind::RuntimeType});
            }
            return;
        }
        case LinkedKind::UnsupportedBranch:
            site.error(5, "unsupported linked dynamic dispatch");
        case LinkedKind::MonitorEnter: case LinkedKind::MonitorTry: case LinkedKind::MonitorOwned:
        case LinkedKind::MonitorExit:
            monitor_fast_path(frame, edge, site);
            return;
        case LinkedKind::StringPointer: {
            const auto address = frame.pop();
            check_string_handle_owner(frame, address, site);
            frame.stack.push_back(address); // Unsafe.AsPointer preserves the verified frame reference.
            return;
        }
        case LinkedKind::StringPoolCall:
            return call_string_pool(frame, edge, site);
        case LinkedKind::MonitorHandle: case LinkedKind::MonitorLeave:
        case LinkedKind::MonitorPulse: case LinkedKind::MonitorPulseAll: case LinkedKind::MonitorWait:
            monitor_transition(frame, edge, site);
            return;
        case LinkedKind::MonitorSlow:
            site.error(5, "contended monitor requires a scheduler");
        case LinkedKind::ThreadStateQuery: {
            const auto id = linked_thread_identity(frame, site);
            if (!frame.linked->thread_state() || !edge.service || edge.service->token != ins.operand ||
                edge.data.size() != 2 || !thread_word(frame.pop(), Kind::I32, id))
                site.error(3, "invalid Thread state QCall");
            // Observe the receiver's existing weak lifetime, including a
            // captured Thread after exit. Never register the invoking owner.
            frame.stack.push_back({edge.data[heap_.thread_slots.alive(id) ? 0u : 1u]});
            return;
        }
        case LinkedKind::ThreadHandle: case LinkedKind::GetCurrentThread: {
            const bool create = edge.kind == LinkedKind::ThreadHandle;
            auto address = frame.pop();
            if (!frame.linked->current_thread(true) || !valid_linked_internal_call(*frame.linked, ins, edge) ||
                address.kind != Kind::ReferenceAddress || address.frame != frame.id || address.index ||
                address.bits != 1 || address.read_only || address.field || address.high || address.stack_backed ||
                address.list_span || address.sql_present || address.count != (create ? 0u : edge.signature.parameters.front().token) ||
                frame.variables.size() != 1 || frame.variables.front().kind != Kind::Null || frame.variables.front().bits)
                site.error(3, "invalid current Thread handle");
            if (create) {
                address.count = edge.signature.result.token;
                frame.stack.push_back(address);
            } else {
                frame.variables.front() = acquire_thread(site);
            }
            return;
        }
        case LinkedKind::ThreadYield:
            frame.stack.push_back({AppDomainState::thread_yield()});
            return;
        case LinkedKind::ThreadSpin:
            while (spins) {
                const auto count = std::min(spins, AppDomainState::spin_batch_size);
                if (count > remaining_) site.error(7, "thread spin budget");
                remaining_ -= count;
                AppDomainState::thread_spin_batch(count);
                spins -= count;
                // Poll due timers on this execution only. Their work also
                // consumes the shared budget. Do not join or pump ready jobs.
                while (deliver_task_timer(site)) {}
            }
            return;
        case LinkedKind::ThreadSleep:
            AppDomainState::thread_sleep_zero();
            return;
        case LinkedKind::CurrentManagedThreadId:
            frame.stack.push_back({AppDomainState::managed_thread_id()});
            return;
        case LinkedKind::GCCollect:
            collect_roots(site, gc::Heap::max_generation);
            return;
        case LinkedKind::ExceptionService: {
            const auto& call = frame.linked->scope.calls.at(ins.operand);
            auto args = frame.take(call.signature.parameters.size());
            const auto receiver = call.signature.instance ? frame.pop() : Value{};
#ifdef NOVACLR_PRIORITY_TRACE
            // Report the original MemberRef and the existing builtin dispatch.
            // A dispatch service can subsequently run the loaded Throw IL.
            // This edge describes the user call into the existing service.
            const auto& caller = *frame.function->method;
            trace_site(*frame.function->origin, caller, ins.il, ins.op, ins.operand);
            trace_site(*frame.function->origin, caller, ins.il,
                           0x10000u + static_cast<uint32_t>(call.builtin), call.id);
#endif
            // run_slice records the raising instruction once, including an existing exception ID.
            const auto result = call.builtin == Builtin::ExceptionExtra
                ? exception_extra(call, receiver, args, site)
                : builtin(call, receiver, args, site);
            if (call.signature.result.kind != Kind::Void) frame.stack.push_back(result);
            return;
        }
        case LinkedKind::AsElementReference: {
            // Keep the same borrow and its access rights. This service cannot
            // grant write access to a readonly address in the suspended frame.
            const auto address = frame.pop();
            const auto& source = frame.variables.at(1);
            if (!frame.linked->borrowed_element_ctor() || frame.linked->borrow->writable() ||
                address.kind != Kind::LinkedU32Reference || !address.read_only ||
                address.frame != source.frame || address.field ||
                address.bits != source.bits || address.index != source.index || address.count != source.count ||
                address.stack_backed != source.stack_backed || address.high != source.high)
                site.error(3, "invalid linked element reference");
            frame.stack.push_back(address);
            return;
        }
        case LinkedKind::Trigonometric: {
            const bool pair = edge.signature.result.kind == Kind::Void;
            const auto cosine = pair ? frame.pop() : Value{};
            const auto sine = pair ? frame.pop() : Value{};
            const auto input = frame.pop();
            const auto kind = edge.signature.parameters.front().kind;
            if (!frame.linked->sincos_pair() || !edge.service || input.kind != kind ||
                (kind != Kind::F32 && kind != Kind::F64))
                site.error(3, "invalid floating trigonometric input");
            Number second{};
            const auto first = trig_internal_call(edge.service->name, input.numeric(), second);
            if (pair) {
                if (sine.frame != frame.id || cosine.frame != frame.id || sine.read_only || cosine.read_only ||
                    !sine.index || !cosine.index || sine.index == cosine.index)
                    site.error(3, "invalid paired floating destination");
                auto& left = linked_float_slot(sine, kind, site);
                auto& right = linked_float_slot(cosine, kind, site);
                left = Value::from(first);
                right = Value::from(second);
            } else frame.stack.push_back(Value::from(first));
            return;
        }
        case LinkedKind::Floor: case LinkedKind::Ceiling: case LinkedKind::ModF:
            linked_floating_service(frame, edge, site);
            return;
        case LinkedKind::TypeToken: {
            const auto& owner = frame.linked->enum_slots.at(0).definition;
            if (owner.image != frame.function->origin || owner.token >> 24 != 2)
                site.error(3, "invalid closed enum type handle");
            frame.stack.push_back({owner.token, Kind::TypeHandle});
            return;
        }
        case LinkedKind::HandleType: {
            const auto source = frame.pop();
            const auto handle = frame.variables.at(0);
            if (source.kind != Kind::ReadOnlyObjectAddress || source.frame != frame.id ||
                source.index || !source.read_only || handle.kind != Kind::TypeHandle ||
                handle.bits >> 24 != 2)
                site.error(3, "invalid runtime type handle");
            frame.stack.push_back({handle.bits, Kind::RuntimeType});
            return;
        }
        case LinkedKind::FieldToken:
            frame.stack.push_back(linked_field_handle(edge, site));
            return;
        case LinkedKind::ByteSpan:
        case LinkedKind::CreateSpan: {
            const bool bytes = edge.kind == LinkedKind::ByteSpan;
            const auto length = bytes ? frame.pop() : Value{};
            auto handle = frame.pop();
            linked_table(handle, Kind::FieldHandle, site);
            const auto origin = linked_tables_[handle.bits - 1]->signature.result;
            if (origin != (bytes ? linked_byte_handle : edge.signature.parameters.at(0)) ||
                (bytes && (length.kind != Kind::I32 || length.bits != handle.count)))
                site.error(3, "invalid linked span constructor input");
            handle.kind = Kind::LinkedU32Span;
            frame.stack.push_back(handle);
            return;
        }
        case LinkedKind::GlobalizationMode:
            frame.stack.push_back({runtime_culture_provider == Type{Kind::InvariantCulture}});
            return;
        case LinkedKind::ReinterpretBytes:
        case LinkedKind::WordOffset: {
            const bool add = edge.kind == LinkedKind::WordOffset;
            const auto offset = add ? frame.pop() : Value{};
            auto address = frame.pop();
            linked_table(address, Kind::LinkedU32Reference, site);
            const auto& field = *linked_tables_[address.bits - 1];
            if (field.signature.result != linked_byte_handle || !linked_word_reference(edge.signature.result) ||
                (address.index & 1u) || (add && offset.kind != (sizeof(void*) == 4 ? Kind::I32 : Kind::I64)))
                site.error(3, "invalid linked word reference");
            // Keep the native offset intact until the complete element fits.
            // A negative IntPtr has a large unsigned representation.
            const uint64_t index = add ? offset.numeric().bits : 0;
            if (index >= (address.count - address.index) / 2)
                site.error(3, "invalid linked word offset");
            address.index += 2 * static_cast<uint32_t>(index);
            frame.stack.push_back(address);
            return;
        }
        case LinkedKind::LittleEndian: {
            const uint16_t one = 1;
            frame.stack.push_back({*reinterpret_cast<const unsigned char*>(&one)});
            return;
        }
        case LinkedKind::ReadUnalignedU2:
            linked_read_bytes(frame, 2, site);
            return;
        case LinkedKind::ReadUnalignedR8: {
            const auto address = frame.pop();
            linked_table(address, Kind::LinkedU32Reference, site);
            uint64_t bits;
            if (!linked_byte_read_r8(*linked_tables_[address.bits - 1], address.count, address.index, bits))
                site.error(3, "invalid linked Double read");
            frame.stack.push_back(Value::from({Kind::F64, bits}));
            return;
        }
        case LinkedKind::ByteElementOffset:
        case LinkedKind::ByteOffset: {
            const auto offset = frame.pop();
            auto address = frame.pop();
            linked_table(address, Kind::LinkedU32Reference, site);
            const auto width = edge.kind == LinkedKind::ByteElementOffset || sizeof(void*) == 4 ? Kind::I32 : Kind::I64;
            if (offset.kind != width ||
                !linked_byte_offset(*linked_tables_[address.bits - 1], address.count,
                                    address.index, offset.numeric().bits, address.index))
                site.error(3, "invalid byte table offset");
            frame.stack.push_back(address);
            return;
        }
        case LinkedKind::WriteUnalignedU4: {
            const auto value = frame.pop();
            const auto ptr = frame.pop();
            if (value.kind != Kind::I32 || ptr.kind != Kind::StackPtr || ptr.read_only)
                site.error(3, "invalid WriteUnalignedU4 operands");
            blocks_.write(ptr.bits, ptr.index, 4, value.bits);
            return;
        }
        case LinkedKind::AsByteReference: {
            const auto ref = frame.pop();
            if (ref.kind != Kind::LinkedU32Reference || !ref.stack_backed || ref.read_only)
                site.error(3, "invalid AsByteReference operand");
            frame.stack.push_back(ref);
            return;
        }
        case LinkedKind::ClearU4Span: {
            const auto byte_len = frame.pop();
            const auto ref = frame.pop();
            const auto count = byte_len.numeric().bits;
            if (ref.kind != Kind::LinkedU32Reference || !ref.stack_backed || ref.read_only ||
                count > uint64_t{ref.count} * 4 || uint64_t{ref.index} + count > blocks_.size(ref.bits))
                site.error(3, "invalid ClearU4Span range");
            blocks_.fill(ref.bits, ref.index, 0, static_cast<uint32_t>(count));
            return;
        }
        case LinkedKind::RandomBytes: {
            const auto len = frame.pop();
            const auto addr = frame.pop();
            if (len.kind != Kind::I32 || len.bits != 4 || addr.kind != Kind::ByRef ||
                addr.read_only || addr.frame != frame.id)
                site.error(3, "invalid RandomBytes arguments");
            auto& dest = slot(addr, site);
            try {
                std::random_device entropy;
                dest = {static_cast<uint32_t>(entropy())};
            } catch (const std::exception&) {
                site.error(5, "HashCode entropy source unavailable");
            }
            return;
        }
        case LinkedKind::WideBox: {
            const auto value = frame.pop();
            const Kind expected = edge.element == linked_int128_tag ? Kind::Int128Bits : Kind::UInt128Bits;
            if (value.kind != expected || value.frame || value.field || value.read_only ||
                value.stack_backed || value.list_span || value.sql_present)
                site.error(3, "invalid wide box operand");
            const uint64_t lo = value.bits | (uint64_t{value.high} << 32);
            const uint64_t hi = value.index | (uint64_t{value.count} << 32);
            linked_wide_boxes_.push_back({edge.element, lo, hi});
            linked_boxes_.push_back({edge.element, static_cast<uint64_t>(linked_wide_boxes_.size())});
            frame.stack.push_back({static_cast<uint32_t>(linked_boxes_.size()), Kind::Object, boxed_payload});
            return;
        }
        case LinkedKind::AddOffset: {
            const auto offset = frame.pop();
            auto address = frame.pop();
            if (frame.linked->wide_int_span()) {
                if (address.kind != Kind::LinkedU32Reference || !address.stack_backed ||
                    offset.kind != (sizeof(void*) == 4 ? Kind::I32 : Kind::I64) ||
                    offset.numeric().bits > address.count ||
                    (offset.numeric().bits == address.count && frame.function->method->name == "get_Item"))
                    site.error(3, "invalid wide span offset");
                const auto delta = static_cast<uint32_t>(offset.numeric().bits);
                address.index += delta * 4u;
                address.count -= delta;
                frame.stack.push_back(address);
                return;
            }
            if (frame.linked->string_data_reader()) {
                linked_string_data(frame, address, site);
                if (offset.kind != (sizeof(void*) == 4 ? Kind::I32 : Kind::I64) ||
                    offset.numeric().bits >= address.count - address.index)
                    site.error(3, "invalid linked character offset");
                address.index += offset.bits;
                frame.stack.push_back(address);
                return;
            }
            if (frame.linked->borrowed_span_item() || frame.linked->borrowed_span_slice()) {
                if (address.kind != Kind::LinkedU32Reference || !address.read_only ||
                    offset.kind != (sizeof(void*) == 4 ? Kind::I32 : Kind::I64) ||
                    offset.numeric().bits > address.count ||
                    (offset.numeric().bits == address.count && !frame.linked->borrowed_span_slice()))
                    site.error(3, "invalid linked element offset");
                address.kind = frame.linked->borrow->view.kind;
                address = slice(address, offset.bits, address.count - offset.bits, site);
                address.kind = Kind::LinkedU32Reference;
                frame.stack.push_back(address);
                return;
            }
            linked_table(address, Kind::LinkedU32Reference, site);
            // The managed indexer performs its own unsigned bounds test.
            // Never turn a bad offset into a pointer or a wrapped index.
            if (offset.kind != (sizeof(void*) == 4 ? Kind::I32 : Kind::I64) ||
                offset.numeric().bits >= address.count - address.index)
                site.error(3, "invalid linked reference offset");
            address.index += offset.bits;
            frame.stack.push_back(address);
            return;
        }
        case LinkedKind::LoadValue: {
            const auto source = frame.pop();
            if (frame.linked->wide_int_typed_compare()) {
                frame.stack.push_back(linked_wide_source(source, frame.linked->wide_int_kind(), site));
                return;
            }
            if (frame.linked->wide_int_hash_combine()) {
                if (source.kind != Kind::NativeAddress || source.frame != frame.id)
                    site.error(3, "invalid HashCode load address");
                const auto val = slot(source, site);
                if (val.kind != Kind::I64) site.error(3, "invalid HashCode slot type");
                frame.stack.push_back(val);
                return;
            }
            if (frame.linked->rune_encoder() || frame.linked->rune_equals_typed()) {
                const auto& self = frame.variables.front();
                if (!linked_rune_address(source, true) || source.frame != self.frame || source.index != self.index)
                    site.error(3, "invalid Rune value borrow");
                const auto value = slot(source, site);
                if (!linked_rune_value(value)) site.error(3, "invalid Rune value");
                frame.stack.push_back(value);
                return;
            }
            const auto value = frame.linked->time_receiver()
                ? linked_time_source(source, frame.linked->time_kind(), site) : linked_decimal_source(source, site);
            frame.stack.push_back(value);
            return;
        }
        case LinkedKind::InitializeValue:
        case LinkedKind::StoreValue: {
            if (frame.linked->wide_int_call()) {
                if (edge.kind == LinkedKind::InitializeValue) {
                    const auto dest = frame.pop();
                    if (dest.kind != Kind::NativeAddress || dest.read_only || dest.frame != frame.id)
                        site.error(3, "invalid wide initobj destination");
                    auto& cell = slot(dest, site);
                    cell = {0, cell.kind};
                    return;
                }
                const auto value = frame.pop();
                const auto dest = frame.pop();
                if (!linked_wide_integer(value.kind) || value.frame || value.field || value.read_only ||
                    value.stack_backed || value.list_span || value.sql_present)
                    site.error(3, "invalid wide store value");
                linked_wide_output(dest, value.kind, site) = value;
                return;
            }
            if (frame.linked->date_pair()) {
                const auto value = frame.pop();
                if (edge.kind != LinkedKind::StoreValue || edge.signature.parameters.at(1) != Type{value.kind} ||
                    value.frame || value.field || value.index || value.count || value.read_only ||
                    value.stack_backed || value.list_span || value.sql_present)
                    site.error(3, "invalid date component value");
                linked_date_output(frame, frame.pop(), value.kind, site) = value;
                return;
            }
            if (frame.linked->stream_segment()) {
                const bool publish = edge.kind == LinkedKind::StoreValue;
                const auto value = publish ? frame.pop() : Value{0, Kind::ByteSegment};
                const auto self = frame.variables.front().bits;
                if (publish != memory_streams_.exposable(self) || value.kind != Kind::ByteSegment ||
                    (value.bits != 0) != publish || value.frame || value.index || value.count || value.field ||
                    value.high || value.stack_backed || value.read_only || value.list_span || value.sql_present)
                    site.error(3, "invalid stream segment publication");
                if (publish) {
                    const auto fields = memory_streams_.memory_fields(self);
                    const auto view = byte_segments_.get(value.bits);
                    if (view.array != fields.buffer || static_cast<uint32_t>(view.offset) != fields.origin ||
                        static_cast<uint32_t>(view.count) != fields.length - fields.origin)
                        site.error(3, "invalid stream segment extent");
                }
                stream_segment_output(frame, frame.pop(), site) = value;
                return;
            }
            if (frame.function->method->type == "System.Text.Rune") {
                const auto value = edge.kind == LinkedKind::InitializeValue ? Value{0, Kind::Rune} : frame.pop();
                if (!linked_rune_value(value)) site.error(3, "invalid linked Rune store");
                linked_rune_output(frame, frame.pop(), site) = value;
                return;
            }
            if (edge.kind != LinkedKind::StoreValue) site.error(3, "invalid linked initialization");
            const auto value = frame.pop();
            if (value.kind != Kind::Decimal) site.error(3, "invalid linked decimal copy");
            linked_decimal_destination(frame, frame.pop(), site) = value;
            return;
        }
        case LinkedKind::LoadField: {
            if (edge.field == LinkedField::ThreadIdentity || edge.field == LinkedField::NativeZero) {
                if (!frame.linked->thread_native()) site.error(3, "invalid Thread field access");
                uint32_t id = 0;
                if (edge.field == LinkedField::ThreadIdentity) {
                    const auto self = frame.pop();
                    site.nonnull(self);
                    id = linked_thread_identity(frame, site);
                    if (!thread_word(self, Kind::SyncPrimitive, sync_primitive::thread_tag | id))
                        site.error(3, "foreign Thread handle");
                }
                frame.stack.push_back({id, Kind::I64});
                return;
            }
            if (edge.field == LinkedField::CurrentThread) {
                if (!frame.linked->current_thread() || ins.op != 0x7e) site.error(3, "invalid current Thread load");
                frame.stack.push_back(current_thread_slot());
                return;
            }
            if (edge.field == LinkedField::TimeSpanMaximum) {
                if (ins.op != 0x7e || edge.signature.result != Type{Kind::TimeSpan} ||
                    !edge.signature.parameters.empty() || !frame.linked->time_static())
                    site.error(3, "invalid linked TimeSpan constant");
                frame.stack.push_back(Value::from(interval_maximum));
                return;
            }
            if (frame.linked->trim_helper() && edge.field == LinkedField::StringEmpty) {
                if (ins.op != 0x7e || edge.signature.result != Type{Kind::String} ||
                    !edge.signature.parameters.empty() || frame.function->method->name != "CreateTrimmedString")
                    site.error(3, "invalid linked String.Empty field");
                frame.stack.push_back({strings_.symbol(u""), Kind::String});
                return;
            }
            if (frame.linked->json_receiver()) {
                linked_json_load(frame, edge.field, site);
                return;
            }
            auto value = frame.pop();
            if (edge.field == LinkedField::Int128Low || edge.field == LinkedField::Int128High) {
                if (value.kind != Kind::Int128Bits || value.frame || value.field || value.read_only ||
                    value.stack_backed || value.list_span || value.sql_present || !frame.linked->time_static())
                    site.error(3, "invalid linked Int128 field");
                const bool high = edge.field == LinkedField::Int128High;
                Value word{high ? value.index : value.bits, Kind::I64};
                word.high = high ? value.count : value.high;
                frame.stack.push_back(word);
                return;
            }
            if (edge.field == LinkedField::ManagedThreadId) {
                if (!linked_thread_receiver(*frame.linked) || value.kind != Kind::SyncPrimitive ||
                    value.bits != frame.variables.front().bits || (value.bits && value.bits <= sync_primitive::thread_tag))
                    site.error(3, "invalid linked thread field receiver");
                site.nonnull(value);
                // A captured Thread retains its own identity even after it exits.
                frame.stack.push_back({value.bits & ~sync_primitive::thread_tag});
                return;
            }
            if (edge.field == LinkedField::CalendarReadOnly) {
                if (!frame.linked->calendar_receiver() || value.kind != Kind::CalendarReference ||
                    value.bits != frame.variables.front().bits)
                    site.error(3, "invalid linked calendar field receiver");
                site.nonnull(value);
                frame.stack.push_back({calendars_.read_only(value.bits)});
                return;
            }
            if ((edge.field == LinkedField::TimeTicks || edge.field == LinkedField::DateNumber ||
                 edge.field == LinkedField::ClockTicks) && ins.op == 0x7c) {
                const bool argument = frame.linked->time_static();
                const auto index = argument ? value.index : 0u;
                const auto address = frame.linked->time_storage_address(index);
                if (address == Type{} || edge.signature.result != address || (ins.operand >> 24) != 4 ||
                    (argument && (value.kind != Kind::TimeSpanAddress || value.frame != frame.id || value.bits != 1)))
                    site.error(3, "invalid linked time field source");
                linked_time_source(value, argument ? Kind::TimeSpan : frame.linked->time_kind(), site);
                frame.stack.push_back({1, address.kind, index, frame.id, true, 0, ins.operand});
                return;
            }
            if (frame.linked->time_kind() == Kind::DateTimeOffset) {
                // Keep the checked outer slot until ldfld. Nested storage is
                // immutable and cannot escape as a writable DateTime address.
                if (edge.field == LinkedField::OffsetDateData) {
                    if (value.kind != Kind::DateTimeAddress || value.field != linked_offset_date_address.token)
                        site.error(3, "invalid nested offset field");
                    value.kind = Kind::DateTimeOffsetAddress;
                    value.field = 0;
                }
                const bool argument = value.kind == Kind::DateTimeOffset;
                if (argument && (edge.field != LinkedField::OffsetMinutes || !frame.linked->time_parameter() ||
                                 value.frame || value.field || value.index || value.count || value.read_only ||
                                 value.stack_backed || value.sql_present || value.list_span))
                    site.error(3, "invalid offset argument field");
                const auto source = argument ? value : linked_time_source(value, Kind::DateTimeOffset, site);
                if (edge.field == LinkedField::OffsetDate) {
                    // ldfld copies the entire DateTime, including its kind bits.
                    // Only ldflda retains the readonly outer slot.
                    if (ins.op == 0x7b && edge.signature.result == Type{Kind::DateTime}) {
                        const auto data = offsets_.fields(source.numeric().bits).date_data;
                        frame.stack.push_back(Value::from({Kind::DateTime, data}));
                        return;
                    }
                    if (ins.op != 0x7c || edge.signature.result != linked_offset_date_address)
                        site.error(3, "invalid offset date load");
                    value.kind = Kind::DateTimeAddress;
                    value.field = linked_offset_date_address.token;
                    frame.stack.push_back(value);
                    return;
                }
                const auto fields = offsets_.fields(source.numeric().bits);
                if (edge.field == LinkedField::OffsetMinutes)
                    frame.stack.push_back(Value::number(fields.minutes));
                else if (edge.field == LinkedField::OffsetDateData)
                    frame.stack.push_back(Value::from({Kind::I64, fields.date_data}));
                else site.error(3, "invalid linked offset field");
                return;
            }
            if (edge.field == LinkedField::DateData || edge.field == LinkedField::TimeTicks ||
                edge.field == LinkedField::DateNumber || edge.field == LinkedField::ClockTicks) {
                const auto kind = edge.field == LinkedField::DateData ? Kind::DateTime :
                    edge.field == LinkedField::TimeTicks ? Kind::TimeSpan :
                    edge.field == LinkedField::DateNumber ? Kind::DateOnly : Kind::TimeOnly;
                if (frame.linked->time_copy_field() && value.kind == kind) {
                    if (frame.linked->time_kind() != kind || value.frame || value.field || value.index || value.count ||
                        value.read_only || value.stack_backed || value.sql_present || value.list_span)
                        site.error(3, "invalid linked time field copy");
                } else if (frame.linked->time_static() || frame.linked->time_interval_factory() ||
                           frame.linked->date_duration()) {
                    const auto& parameters = frame.function->signature.parameters;
                    const auto field_parameter = frame.linked->date_duration() && frame.linked->time_static() ? 1u : 0u;
                    if (field_parameter >= parameters.size() || parameters[field_parameter] != Type{kind} ||
                        value.kind != kind || value.frame || value.field || value.index || value.count ||
                        value.read_only || value.stack_backed || value.sql_present || value.list_span)
                        site.error(3, "invalid linked time field value");
                } else {
                    if (kind != frame.linked->time_kind()) site.error(3, "invalid linked time field");
                    value = linked_time_source(value, kind, site);
                }
                const auto bits = value.numeric().bits;
                if (kind == Kind::DateOnly) frame.stack.push_back(Value::number(date_only_storage(bits)));
                else frame.stack.push_back(Value::from({Kind::I64, bits}));
                return;
            }
            if (edge.field == LinkedField::TupleItem1 || edge.field == LinkedField::TupleItem2) {
                if (edge.signature.result == Type{Kind::I64}) {
                    if (value.kind != Kind::IntPair || !frame.linked->time_wrap())
                        site.error(3, "invalid linked Int64 tuple receiver");
                    check_linked_pair(value, linked_i8_pair, site);
                    const bool second = edge.field == LinkedField::TupleItem2;
                    Value word{second ? value.high : value.bits, Kind::I64};
                    word.high = second ? value.count : value.index;
                    frame.stack.push_back(word);
                    return;
                }
                if (value.kind != Kind::ValueTuple) site.error(3, "invalid linked tuple receiver");
                check_linked_tuple(value, 0xf2, site);
                const auto items = tuple_data(value, site);
                frame.stack.push_back(Value::number(items[edge.field == LinkedField::TupleItem1 ? 0 : 1]));
                return;
            }
            if (edge.field == LinkedField::RuneValue) {
                if (frame.function->signature.instance) {
                    const auto& self = frame.variables.front();
                    if (!linked_rune_address(value, true) || value.frame != self.frame || value.index != self.index)
                        site.error(3, "invalid Rune field borrow");
                    value = slot(value, site);
                }
                if (!linked_rune_value(value)) site.error(3, "invalid linked Rune receiver");
                frame.stack.push_back({value.bits});
                return;
            }
            if (edge.field == LinkedField::HalfValue) {
                if (frame.linked->exponent_reader()) value = linked_exponent_source(frame, value, site);
                if (value.kind != Kind::HalfBits) site.error(3, "invalid linked Half receiver");
                frame.stack.push_back({static_cast<uint16_t>(value.bits)});
                return;
            }
            if (edge.field == LinkedField::NFloatValue) {
                if (value.kind != Kind::NFloatBits) site.error(3, "invalid linked NFloat receiver");
                const auto kind = sizeof(void*) == 8 ? Kind::F64 : Kind::F32;
                frame.stack.push_back(Value::from({kind, value.numeric().bits}));
                return;
            }
            if (edge.field == LinkedField::SynchronizedStream) {
                const auto inner = memory_streams_.synchronized_inner(value.bits);
                if (!frame.linked->sync_stream_receiver() || value.kind != Kind::IoRecord || !inner ||
                    value.bits != frame.variables.front().bits || value.frame || value.field)
                    site.error(3, "invalid synchronized stream field");
                frame.stack.push_back({inner, Kind::IoRecord});
                return;
            }
            if (frame.linked->stream_receiver()) {
                if (value.kind != Kind::IoRecord || value.bits != frame.variables.front().bits ||
                    !memory_streams_.is_memory_instance(value.bits))
                    site.error(3, "invalid linked stream field receiver");
                const auto fields = memory_streams_.memory_fields(value.bits);
                switch (edge.field) {
                case LinkedField::StreamOpen: frame.stack.push_back({fields.open}); break;
                case LinkedField::StreamWritable: frame.stack.push_back({fields.writable}); break;
                case LinkedField::StreamOrigin: frame.stack.push_back({fields.origin}); break;
                case LinkedField::StreamPosition: frame.stack.push_back({fields.position}); break;
                case LinkedField::StreamLength: frame.stack.push_back({fields.length}); break;
                case LinkedField::StreamCapacity: frame.stack.push_back({fields.capacity}); break;
                case LinkedField::StreamExposable:
                    frame.stack.push_back({memory_streams_.exposable(value.bits)});
                    break;
                case LinkedField::StreamExpandable: frame.stack.push_back({fields.expandable}); break;
                case LinkedField::StreamBuffer:
                    frame.stack.push_back({fields.buffer, Kind::ByteArray, 0, frame.id, !frame.linked->changes_length()});
                    break;
                default: site.error(3, "invalid linked stream field");
                }
                return;
            }
            if (frame.linked->builder_receiver()) {
                site.nonnull(value);
                const auto& self = frame.variables.front();
                if (value.kind != Kind::Builder || value.bits != self.bits || !value.index || value.index > self.index)
                    site.error(3, "invalid builder chunk reference");
                const auto layout = builders_.chunk_layout(value.bits, value.index);
                switch (edge.field) {
                case LinkedField::BuilderChars:
                    frame.stack.push_back({value.bits, Kind::CharArray, value.index, frame.id,
                                           !frame.linked->builder_writer(), layout.capacity});
                    return;
                case LinkedField::BuilderPrevious:
                    frame.stack.push_back({value.index == 1 ? 0u : value.bits, Kind::Builder, value.index - 1});
                    return;
                case LinkedField::BuilderLength: frame.stack.push_back({layout.length}); return;
                case LinkedField::BuilderOffset: frame.stack.push_back({layout.offset}); return;
                case LinkedField::BuilderMaximum: frame.stack.push_back({layout.maximum}); return;
                default: site.error(3, "invalid builder field");
                }
            }
            if (edge.field == LinkedField::StringData) {
                site.nonnull(value);
                if (!frame.linked->string_data_reader() || value.kind != Kind::String ||
                    value.bits != frame.variables.front().bits)
                    site.error(3, "invalid linked string field address");
                const auto size = static_cast<uint32_t>(strings_.text(value.bits).size());
                frame.stack.push_back({value.bits, Kind::LinkedU32Reference, 0, frame.id, true, size});
                return;
            }
            if (edge.field == LinkedField::StringFirstChar) {
                const bool trim = frame.linked->trim_entry() && frame.function->method->name == "Trim";
                if (value.kind != Kind::String || (!trim && !frame.linked->string_char_test()) ||
                    value.bits != frame.variables.front().bits)
                    site.error(3, "invalid first character receiver");
                site.nonnull(value);
                // The VM-owned UTF-16 string has a trailing NUL even when empty.
                frame.stack.push_back({static_cast<uint32_t>(strings_.text(value.bits).c_str()[0])});
                return;
            }
            if (edge.field == LinkedField::StringLength) {
                if (value.kind != Kind::String) site.error(3, "invalid string field receiver");
                site.nonnull(value);
                frame.stack.push_back({static_cast<uint32_t>(strings_.text(value.bits).size())});
                return;
            }
            if (edge.field == LinkedField::ListSize || edge.field == LinkedField::ListItems) {
                site.nonnull(value);
                if (!frame.linked->list_receiver() || value.kind != Kind::IntList ||
                    !value.bits || value.bits != frame.variables.front().bits)
                    site.error(3, "invalid linked list field receiver");
                if (edge.field == LinkedField::ListItems) {
                    // The verified leaf immediately consumes this borrow via
                    // ldlen. Keep the owner id and frame, never a host pointer.
                    int_lists_.items(value.bits);
                    frame.stack.push_back({value.bits, Kind::LinkedI32Array, 0, frame.id, true});
                } else {
                    frame.stack.push_back(Value::number(int_lists_.length(value.bits)));
                }
                return;
            }
            if (edge.field == LinkedField::SpanLength || edge.field == LinkedField::SpanReference) {
                if (frame.linked->wide_int_span()) {
                    if (value.kind == Kind::LinkedU32SpanAddress) value = slot(value, site);
                    if (value.kind != Kind::LinkedU32Span || !value.stack_backed)
                        site.error(3, "invalid wide span field receiver");
                    if (edge.field == LinkedField::SpanLength) {
                        frame.stack.push_back({value.count});
                    } else {
                        value.kind = Kind::LinkedU32Reference;
                        value.read_only = (frame.linked->receiver == linked_wide_ro_span_address);
                        frame.stack.push_back(value);
                    }
                    return;
                }
                if (frame.linked->borrowed_span_receiver()) {
                    value = borrowed_span(*frame.linked, value, site);
                } else {
                    value = linked_slot(value, Kind::LinkedU32Span, site);
                    linked_table(value, Kind::LinkedU32Span, site);
                }
                if (edge.field == LinkedField::SpanLength) {
                    frame.stack.push_back({value.count});
                } else {
                    value.kind = Kind::LinkedU32Reference;
                    frame.stack.push_back(value);
                }
                return;
            }
            if (edge.field == LinkedField::WideLower || edge.field == LinkedField::WideUpper) {
                if (value.kind == Kind::NativeAddress && frame.linked->wide_int_receiver())
                    value = linked_wide_source(value, frame.linked->wide_int_kind(), site);
                if (!linked_wide_integer(value.kind))
                    site.error(3, "invalid linked wide field receiver");
                const auto word = edge.field == LinkedField::WideLower
                    ? value.bits | (uint64_t{value.high} << 32) : value.index | (uint64_t{value.count} << 32);
                frame.stack.push_back(Value::from({Kind::I64, word}));
                return;
            }
            if (value.kind == Kind::DecimalAddress) value = linked_decimal_source(value, site);
            if (value.kind != Kind::Decimal) site.error(3, "invalid linked field receiver");
            const auto& words = decimals_.get(value.bits);
            switch (edge.field) {
            case LinkedField::DecimalFlags: frame.stack.push_back({words[3]}); break;
            case LinkedField::DecimalHigh: frame.stack.push_back({words[2]}); break;
            case LinkedField::DecimalLow64:
                frame.stack.push_back(Value::from({Kind::I64, words[0] | (uint64_t{words[1]} << 32)}));
                break;
            default: site.error(3, "invalid linked field load");
            }
            return;
        }
        case LinkedKind::StoreField: {
            if (edge.field == LinkedField::ThreadHandleValue) {
                const auto word = frame.pop();
                const auto self = frame.pop();
                if (!frame.linked->thread_handle_ctor() || frame.variables.size() != 3 ||
                    !thread_word(word, Kind::I64, frame.variables.at(1).bits) ||
                    self.kind != Kind::ReadOnlyObjectAddress || self.frame != frame.id || self.bits != 1 ||
                    self.index != 2 || self.read_only || self.field || self.high || self.count ||
                    self.stack_backed || self.sql_present || self.list_span || frame.variables.at(2).kind != Kind::Void)
                    site.error(3, "invalid ThreadHandle field store");
                frame.variables.at(2) = {word.bits};
                return;
            }
            if (edge.field == LinkedField::CurrentThread) {
                if (!frame.linked->current_thread(true) || ins.op != 0x80) site.error(3, "invalid current Thread store");
                check_current_thread(frame.pop(), site, true);
                return;
            }
            if (frame.linked->json_setter()) {
                linked_json_store(frame, edge.field, site);
                return;
            }
            const auto field = frame.pop();
            if (edge.field == LinkedField::SynchronizedStream) return initialize_stream(frame, field, site);
            if (edge.field == LinkedField::StringHandlePointer) return store_string_handle(frame, field, site);
            if (frame.linked->exception_initializer()) {
                const auto self = linked_exception_value(frame.pop(), 0x12, site);
                if (!self.bits || self.bits != frame.variables.front().bits || field.frame || field.field ||
                    field.stack_backed || field.read_only || field.index || field.high)
                    site.error(3, "invalid exception field store");
                auto& error = exception_types_.at(self.bits - 1);
                if (edge.field == LinkedField::ExceptionMessage && field.kind == Kind::String) {
                    if (field.bits) strings_.text(field.bits);
                    error.original = error.message = field.bits;
                } else if (edge.field == LinkedField::ExceptionInner &&
                           (field.kind == Kind::Exception || (field.kind == Kind::Null && !field.bits))) {
                    error.inner = field.bits;
                } else if (edge.field == LinkedField::ExceptionCode && field.kind == Kind::I32) {
                    error.xcode = field.bits;
                } else if (edge.field == LinkedField::ExceptionResult && field.kind == Kind::I32) {
                    error.hresult = field.bits;
                } else {
                    site.error(3, "invalid exception field");
                }
                return;
            }
            if (frame.linked->stream_receiver()) {
                const auto self = frame.pop();
                if (self.kind != Kind::IoRecord || self.bits != frame.variables.front().bits ||
                    !memory_streams_.is_memory_instance(self.bits))
                    site.error(3, "invalid linked stream receiver");
                const bool writing = frame.linked->changes_length();
                if (edge.field == LinkedField::StreamBuffer && frame.linked->capacity_setter() &&
                    field.kind == Kind::ByteArray && field.frame == frame.id && !field.read_only) {
                    memory_streams_.store_buffer(self.bits, bytes_, field.bits, frame.variables.at(1).bits);
                } else if (field.kind != Kind::I32) {
                    site.error(3, "invalid linked stream field type");
                } else if (edge.field == LinkedField::StreamCapacity && frame.linked->capacity_setter() &&
                           field.bits == frame.variables.at(1).bits) {
                    memory_streams_.store_capacity(self.bits, bytes_, field.bits);
                } else if (edge.field == LinkedField::StreamLength && writing) {
                    memory_streams_.store_length(self.bits, field.bits, frame.linked->length_setter());
                } else if (edge.field == LinkedField::StreamPosition) {
                    const bool reading = frame.linked->array_reader() || frame.linked->span_transfer() ||
                        frame.function->method->name == "ReadByte" ||
                        (frame.function->method->name == "InternalEmulateRead" &&
                         field.bits != memory_streams_.memory_fields(self.bits).position);
                    if (writing && !memory_streams_.memory_fields(self.bits).writable)
                        site.error(3, "invalid linked write position");
                    memory_streams_.store_position(self.bits, field.bits, reading || writing);
                } else site.error(3, "invalid linked stream field store");
                return;
            }
            if (frame.linked->wide_int_span_ctor()) {
                linked_wide_span_store(frame, edge, field, frame.pop(), site);
                return;
            }
            if (frame.linked->wide_int_tuple_ctor()) {
                linked_wide_tuple_store(frame, edge, field, frame.pop(), site);
                return;
            }
            const bool signed_pair = frame.linked->receiver == linked_int128_address;
            const bool unsigned_pair = frame.linked->receiver == linked_uint128_address;
            if (frame.linked->time_receiver() && !signed_pair) {
                auto& value = linked_record_destination(frame, frame.pop(), site);
                const auto kind = frame.linked->time_kind();
                if (kind == Kind::DateTimeOffset) {
                    const bool date = edge.field == LinkedField::OffsetDate;
                    const auto bit = date ? 1u : 2u;
                    if ((!date && edge.field != LinkedField::OffsetMinutes) || value.kind != Kind::Void ||
                        (value.count & bit) || field.kind != (date ? Kind::DateTime : Kind::I32))
                        site.error(3, "invalid linked offset field store");
                    if (date) {
                        value.bits = field.bits;
                        value.high = field.high;
                    } else {
                        value.index = field.bits;
                    }
                    value.count |= bit;
                    return;
                }
                const auto expected = kind == Kind::DateTime ? LinkedField::DateData :
                    kind == Kind::TimeSpan ? LinkedField::TimeTicks :
                    kind == Kind::DateOnly ? LinkedField::DateNumber : LinkedField::ClockTicks;
                if (field.kind != (kind == Kind::DateOnly ? Kind::I32 : Kind::I64) ||
                    value.kind != Kind::Void || edge.field != expected)
                    site.error(3, "invalid linked time field store");
                const auto bits = field.numeric().bits;
                value = Value::from({kind, kind == Kind::DateOnly ? date_only_ticks(static_cast<uint32_t>(bits)) : bits});
                return;
            }
            if (frame.linked->time_tuple_ctor() || signed_pair || unsigned_pair) {
                auto& value = linked_record_destination(frame, frame.pop(), site);
                const bool wide_pair = signed_pair || unsigned_pair;
                const bool wide = wide_pair || frame.linked->receiver == linked_i8_pair_address;
                const auto first = signed_pair ? LinkedField::Int128Low :
                    unsigned_pair ? LinkedField::WideLower : LinkedField::TupleItem1;
                const auto second = signed_pair ? LinkedField::Int128High :
                    unsigned_pair ? LinkedField::WideUpper : LinkedField::TupleItem2;
                if (value.kind != Kind::Void || (wide_pair && field.kind != Kind::I64) ||
                    (edge.field != first && edge.field != second))
                    site.error(3, "invalid linked two-field store");
                const uint32_t index = edge.field == first ? 0u : 1u;
                const auto& fields = frame.function->signature.parameters;
                if (!wide_pair)
                    linked_argument(field, fields.at(index).kind, frame.linked->slots.parameters.at(index), site);
                // Hold the first word privately until its sibling is initialized.
                if (!value.count) {
                    value.bits = field.bits;
                    value.high = field.high;
                    value.index = index;
                    value.count = 1;
                } else {
                    if (value.index != 1 - index) site.error(3, "repeated linked record field");
                    if (wide_pair) {
                        // Preserve the same little-endian order as wide_pack.
                        Value number{index ? value.bits : field.bits,
                                     signed_pair ? Kind::Int128Bits : Kind::UInt128Bits};
                        number.high = index ? value.high : field.high;
                        number.index = index ? field.bits : value.bits;
                        number.count = index ? field.high : value.high;
                        value = number;
                        return;
                    }
                    if (field.kind == Kind::F32 || field.kind == Kind::F64) {
                        if (native_pairs_.size() >= 65536) site.error(7, "native pair storage limit");
                        value.kind = field.kind;
                        const auto previous = value.numeric();
                        const auto current = field.numeric();
                        native_pairs_.push_back({index ? previous : current, index ? current : previous});
                        value = {static_cast<uint32_t>(native_pairs_.size()), Kind::NativePair};
                        return;
                    }
                    if (wide) {
                        // Match the IntPair projection: two low words followed by
                        // their high words in index and count, with no borrow.
                        Value pair{index ? value.bits : field.bits, Kind::IntPair};
                        pair.high = index ? field.bits : value.bits;
                        pair.index = index ? value.high : field.high;
                        pair.count = index ? field.high : value.high;
                        value = pair;
                        return;
                    }
                    TupleData items{};
                    const auto tag = linked_integer_tuple_tag(frame.linked->arguments.declaring);
                    if (metadata::record_shape::is_tuple(tag)) {
                        // Replay the first store at its own width. A nested
                        // argument holds an immutable tuple handle, not bytes.
                        const auto prior = fields.at(1 - index);
                        Value previous{value.bits, prior.kind, prior.token};
                        previous.high = value.high;
                        mixed_item(items, tag, 1 - index, &previous, site);
                        mixed_item(items, tag, index, &field, site);
                        value = make_value_tuple(items, site, tag);
                    } else {
                        items[index] = field.integer();
                        items[1 - index] = value.integer();
                        value = make_value_tuple(items, site);
                    }
                }
                return;
            }
            if (edge.field == LinkedField::RuneValue) {
                auto& dest = linked_rune_destination(frame, frame.pop(), site);
                if (dest.kind != Kind::Void || field.kind != Kind::I32)
                    site.error(3, "invalid linked Rune field store");
                dest = {field.bits, Kind::Rune};
                return;
            }
            if (frame.linked->borrowed_span_ctor()) {
                auto& slot_value = linked_span_destination(frame, frame.pop(), site);
                if (edge.field == LinkedField::SpanReference && slot_value.kind == Kind::Void &&
                    field.kind == Kind::LinkedU32Reference && field.read_only && !field.field) {
                    slot_value = field;
                } else if (edge.field == LinkedField::SpanLength && slot_value.kind == Kind::LinkedU32Reference &&
                           field.kind == Kind::I32 && field.bits <= slot_value.count) {
                    slot_value.count = field.bits;
                    slot_value.kind = Kind::LinkedU32Span;
                } else site.error(3, "invalid linked span field store");
                return;
            }
            if (field.kind != (edge.field == LinkedField::DecimalLow64 ? Kind::I64 : Kind::I32))
                site.error(3, "invalid linked field store");
            auto& value = linked_decimal_destination(frame, frame.pop(), site);
            auto words = decimals_.get(value.bits);
            switch (edge.field) {
            case LinkedField::DecimalFlags: words[3] = field.bits; break;
            case LinkedField::DecimalHigh: words[2] = field.bits; break;
            case LinkedField::DecimalLow64:
                words[0] = field.bits;
                words[1] = field.high;
                break;
            default: site.error(3, "invalid linked Decimal field");
            }
            value = Value::from(decimals_.from_bits(words));
            return;
        }
        case LinkedKind::BitCast:
            frame.stack.push_back(Value::from({edge.signature.result.kind, frame.pop().numeric().bits}));
            return;
        case LinkedKind::Capability:
            // The next instruction is an unconditional software branch.
            return;
        case LinkedKind::Literal:
            // ldstr identities are shared across the caller's and callee's #US heaps.
            frame.stack.push_back({strings_.symbol(edge.text), Kind::String});
            return;
        case LinkedKind::NewBytes:
        case LinkedKind::EmptyBytes: {
            const auto size = edge.kind == LinkedKind::NewBytes ? frame.pop() : Value{0};
            if (!frame.linked->capacity_setter() || size.kind != Kind::I32 ||
                size.bits != frame.variables.at(1).bits || size.bits > 0x7fffffffu)
                site.error(3, "invalid linked byte count");
            auto id = size.bits ? bytes_.create(static_cast<int32_t>(size.bits)) : empty_stream_buffer();
            if (!id) {
                if (!empty_bytes_) empty_bytes_ = bytes_.create(0);
                id = empty_bytes_;
            }
            frame.stack.push_back({id, Kind::ByteArray, 0, frame.id, false});
            return;
        }
        case LinkedKind::ClearBytes: {
            const auto args = frame.take(3);
            const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
            if (!frame.linked->changes_length() || !fields.writable || args[0].kind != Kind::ByteArray ||
                args[0].frame != frame.id || args[0].read_only || args[0].bits != fields.buffer ||
                args[1].kind != Kind::I32 || args[2].kind != Kind::I32 || args[1].bits != fields.length ||
                fields.length > fields.capacity || fields.capacity > bytes_.size(fields.buffer))
                site.error(3, "invalid linked clear range");
            // A valid caller can exceed the actual array extent, including
            // when an Int32 offset rolls over before the managed clear.
            if (args[2].bits > bytes_.size(fields.buffer) - fields.length)
                site.error(6, "System.IndexOutOfRangeException");
            if (args[2].bits > fields.capacity - fields.length)
                site.error(3, "linked clear would escape stream window");
            bytes_.zero_memory(BinaryView{fields.buffer, args[1].bits, args[2].bits});
            return;
        }
        case LinkedKind::CopyBytes: {
            auto args = frame.take(5);
            const auto fields = memory_streams_.memory_fields(frame.variables.front().bits);
            const auto& source = args[0];
            const auto& dest = args[2];
            const auto count = args[4].bits;
            if (args[1].kind != Kind::I32 || args[3].kind != Kind::I32 || args[4].kind != Kind::I32)
                site.error(3, "invalid linked byte range");
            if (frame.linked->stream_writer()) {
                linked_array_range(frame, source, args[1].bits, count, site);
                linked_stream_write(frame, dest, args[3].bits, count, site);
            } else {
                if (source.kind != Kind::ByteArray || source.frame != frame.id || !source.read_only ||
                    source.bits != fields.buffer) site.error(3, "invalid linked source");
                if (frame.linked->capacity_setter()) {
                    if (!fields.expandable || fields.origin || args[1].bits || args[3].bits ||
                        dest.kind != Kind::ByteArray || dest.frame != frame.id || dest.read_only ||
                        dest.bits != frame.variables.at(2).bits || count != fields.length ||
                        count > bytes_.size(dest.bits)) site.error(3, "invalid linked resize range");
                } else {
                    linked_array_range(frame, dest, args[3].bits, count, site);
                    if (args[1].bits != fields.position || fields.position > fields.length ||
                        count > fields.length - fields.position) site.error(3, "invalid linked source range");
                }
            }
            Call copy{};
            copy.builtin = Builtin::Buffer;
            copy.id = static_cast<uint32_t>(BufferOp::BlockCopy);
            buffer_call(copy, args, site);
            return;
        }
        case LinkedKind::Resource: {
            const auto text = frame.pop();
            site.nonnull(text);
            const auto id = linked_resource_id(*frame.linked->module, *frame.function->origin, text.bits, site);
            frame.stack.push_back({id, Kind::String});
            return;
        }
        case LinkedKind::Box: {
            // Both escaping heap boxes and private formatter boxes consume
            // the same linked execution allowance.
            if (linked_box_count_ >= 65536) site.error(7, "linked box count limit");
            ++linked_box_count_;
            if (frame.linked->local_comparer()) {
                const auto value = frame.pop();
                if (edge.element != 0x11 || value.kind != Kind::Struct || value.frame || value.field ||
                    values_.type(value.bits) != local_comparer_owner(frame.linked->receiver))
                    site.error(3, "invalid local comparer box");
                frame.stack.push_back({values_.box(value.bits), Kind::BoxedStruct});
                return;
            }
            if (frame.linked->time_comparer()) {
                const auto value = frame.pop();
                if (edge.element != 0x11 || value.kind != time_comparer_element(frame.linked->receiver) ||
                    (value.kind != Kind::TimeSpan && !date_type(value.kind)) ||
                    value.frame || value.field || value.stack_backed || value.kind != edge.signature.parameters.at(0).kind)
                    site.error(3, "invalid closed comparer box");
                const auto id = value.kind == Kind::TimeSpan ? storage_.box_i64(value.numeric().bits, Kind::TimeSpan)
                    : storage_.object(0);
                if (value.kind != Kind::TimeSpan) boxed_dates_[id] = value.numeric();
                frame.stack.push_back({id, Kind::Object});
                return;
            }
            if ((ins.operand >> 24) == 2 && !edge.element) {
                const auto value = frame.pop();
                if (value.kind != edge.signature.parameters.at(0).kind ||
                    (value.kind != Kind::I32 && value.kind != Kind::I64)) site.error(3, "invalid linked integer box");
                const auto id = value.kind == Kind::I32 ? storage_.box(value.integer()) :
                    storage_.box_i64(value.numeric().bits, Kind::I64);
                frame.stack.push_back({id, Kind::Object});
                return;
            }
            const auto value = frame.pop();
            if (value.kind != edge.signature.parameters.at(0).kind || !linked_public_value(value.kind) ||
                (edge.element == 0x11) != (value.kind == Kind::Decimal))
                site.error(3, "invalid linked box payload");
            const auto bits = value.kind == Kind::Decimal ? value.bits :
                linked_narrow(edge.element, value.numeric().bits);
            if (frame.linked->json_token_error())
                linked_boxes_.push_back({edge.element, bits, frame.linked->module, ins.operand});
            else
                linked_boxes_.push_back({edge.element, bits});
            frame.stack.push_back({static_cast<uint32_t>(linked_boxes_.size()), Kind::Object, boxed_payload});
            return;
        }
        case LinkedKind::Format: {
            if (edge.signature.parameters.size() == 2 && !frame.linked->json_token_error()) {
                // A concrete Int32 uses the same managed box as Exception.ActualValue.
                const auto argument = frame.pop();
                const auto format = frame.pop();
                site.nonnull(format);
                const auto first = linked_format_argument(argument, site);
                const auto text = linked_format(strings_.text(format.bits), first.tag, first.bits, &decimals_);
                frame.stack.push_back({strings_.create(text), Kind::String});
                return;
            }
            if (frame.linked->json_token_error()) {
                const bool comparison = edge.signature.parameters.size() == 2;
                const auto expected = comparison ? Value{} : frame.pop();
                const auto actual = linked_box(frame.pop(), site);
                const auto format = frame.pop();
                if (actual.tag != 5 || !actual.owner || actual.owner != frame.linked->module ||
                    !actual.token || (!comparison && expected.kind != Kind::String) || format.kind != Kind::String)
                    site.error(3, "invalid linked token format");
                if (!comparison) site.nonnull(expected);
                site.nonnull(format);
                auto& names = linked_enum_names_[actual.owner];
                auto entry = names.find(actual.token);
                if (entry == names.end())
                    entry = names.emplace(actual.token, read_byte_enum(*actual.owner, actual.token)).first;
                const auto* literal = enum_name(entry->second, static_cast<uint32_t>(actual.bits));
                const auto name = literal ? *literal : builder_scalar(actual.tag, actual.bits);
                const auto text = comparison ? linked_format(strings_.text(format.bits), name) :
                                               linked_format(strings_.text(format.bits), name, strings_.text(expected.bits));
                frame.stack.push_back({strings_.create(text), Kind::String});
                return;
            }
            if (frame.linked->enum_error()) {
                const auto name = frame.pop();
                const auto number = linked_box(frame.pop(), site);
                const auto format = frame.pop();
                if (name.kind != Kind::String || number.tag != 8 || format.kind != Kind::String)
                    site.error(3, "invalid linked enum format");
                site.nonnull(name);
                site.nonnull(format);
                const auto text = linked_format(strings_.text(format.bits), builder_scalar(number.tag, number.bits),
                                                strings_.text(name.bits));
                frame.stack.push_back({strings_.create(text), Kind::String});
                return;
            }
            const auto tail = frame.pop();
            const auto argument = frame.pop();
            const bool named = edge.signature.parameters.size() == 4;
            const auto name = named ? frame.pop() : Value{};
            const std::u16string empty;
            if (named && name.kind != Kind::String && !(name.kind == Kind::Null && !name.bits))
                site.error(3, "invalid linked resource name");
            const auto format = frame.pop();
            site.nonnull(format);
            std::u16string text;
            if (!named && (argument.kind == Kind::String || argument.kind == Kind::Null)) {
                const auto& first = argument.bits ? strings_.text(argument.bits) : empty;
                if (tail.kind == Kind::String || tail.kind == Kind::Null) {
                    text = linked_format(strings_.text(format.bits), first, tail.bits ? strings_.text(tail.bits) : empty);
                } else {
                    const auto second = linked_box(tail, site);
                    text = linked_format(strings_.text(format.bits), first, second.tag, second.bits, &decimals_);
                }
            } else {
                const auto first = linked_box(argument, site);
                const auto second = linked_box(tail, site);
                if ((first.tag == linked_int128_tag || first.tag == linked_uint128_tag) &&
                    (second.tag == linked_int128_tag || second.tag == linked_uint128_tag)) {
                    const auto& w1 = linked_wide_boxes_.at(static_cast<size_t>(first.bits - 1));
                    const auto& w2 = linked_wide_boxes_.at(static_cast<size_t>(second.bits - 1));
                    text = linked_format(
                        strings_.text(format.bits),
                        linked_wide_decimal_text(w1.tag == linked_int128_tag, w1.lo, w1.hi),
                        linked_wide_decimal_text(w2.tag == linked_int128_tag, w2.lo, w2.hi),
                        named ? (name.bits ? &strings_.text(name.bits) : &empty) : nullptr);
                } else {
                    text = linked_format(strings_.text(format.bits), first.tag, first.bits,
                                         second.tag, second.bits, &decimals_,
                                         named ? (name.bits ? &strings_.text(name.bits) : &empty) : nullptr);
                }
            }
            frame.stack.push_back({strings_.create(text), Kind::String});
            return;
        }
        case LinkedKind::Construct: {
            if (edge.service && (edge.service->type == "System.ArgumentNullException" ||
                edge.signature.parameters.size() == 2)) {
                const auto count = edge.signature.parameters.size();
                Call ctor{};
                ctor.builtin = Builtin::ExceptionCtor;
                const auto operation = count == 1 ? ExceptionOp::Name :
                    edge.service->type == "System.ArgumentException" ? ExceptionOp::MessageName : ExceptionOp::NameMessage;
                ctor.id = static_cast<uint32_t>(operation);
                frame.stack.push_back(exception_extra(ctor, {}, frame.take(count), site, edge.exception));
                return;
            }
            const auto id = exception_id(edge.exception, site);
            auto& error = exception_types_.at(id - 1);
            if (!edge.signature.parameters.empty()) {
                error.arity = static_cast<unsigned>(edge.signature.parameters.size());
                error.message = frame.pop().bits;
                if (error.arity == 1 && (std::string_view(edge.exception) == "System.ArgumentNullException" ||
                                         std::string_view(edge.exception) == "System.ArgumentOutOfRangeException")) {
                    error.parameter = error.message;
                    error.message = exception_text(strings_, edge.exception, 0, error.parameter, 0);
                }
                uint32_t suffix = 0;
                if (error.arity == 3) {
                    // A linked scalar box is private. A caught exception must
                    // retain its payload in the ordinary managed object store.
                    const auto value = frame.pop();
                    const auto actual = linked_box(value, site);
                    if (value.index == boxed_payload) {
                        if (!linked_range_integer(actual.tag))
                            site.error(5, "unsupported linked exception value");
                        const auto box_id = actual.tag < 10 ?
                            storage_.box(interp::signed_bits(static_cast<uint32_t>(actual.bits)),
                                         actual.tag == 9 ? Kind::U32 : Kind::I32) :
                            storage_.box_i64(actual.bits, actual.tag == 11 ? Kind::U64 : Kind::I64);
                        error.actual = {box_id, Kind::Object};
                    } else {
                        // Retain the identity of a concrete Int32 or Int64 box.
                        error.actual = value;
                    }
                    suffix = value.index != boxed_payload && actual.tag == 8
                        ? integer_text(strings_, static_cast<uint32_t>(actual.bits))
                        : strings_.create(builder_scalar(actual.tag, actual.bits));
                }
                if (error.arity >= 2) {
                    error.parameter = frame.pop().bits;
                    error.original = error.message;
                    error.message = exception_text(strings_, edge.exception, error.message, error.parameter, suffix);
                }
            }
            frame.stack.push_back({id, Kind::Exception});
            return;
        }
        default:
            site.error(3, "invalid linked edge");
        }
    }
