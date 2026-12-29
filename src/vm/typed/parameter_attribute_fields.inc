    // These cells are local to one provider invocation. References are
    // indices, including the cached constructor and its typed argument array.
    Cell attribute_value, iterator_array, iterator_index, iterator_end;
    bool initializing_empty = false, stored_empty = false, using_empty = false;
    const auto record_array = [&](Tag tag, uint32_t count) {
        Cell result{1, tag};
        result.length = count;
        return result;
    };
    const auto attribute_load = [&](uint32_t owner, std::string_view name, Cell item) -> Cell {
        if (item.tag == Tag::Attribute && item.bits == attribute_type && owner == attribute_type &&
            ((name == "_dec" && attribute_value.tag == Tag::Decimal) ||
             (name == "_date" && attribute_value.tag == Tag::Date))) return attribute_value;
        if (item.tag == Tag::Decimal && named(owner, "System", "Decimal") && name == "_flags")
            return {item.upper >> 32};
        if (item.tag == Tag::Record && named(owner, reflection_ns, "RuntimeCustomAttributeData")) {
            if (name == "m_ctor") return {attribute_type, Tag::Constructor};
            if (name == "m_typedCtorArgs") return record_array(Tag::Arguments, argument_count);
        }
        if (item.tag == Tag::Constructor && named(owner, reflection_ns, "RuntimeConstructorInfo")) {
            if (name == "m_declaringType") return {attribute_type, Tag::Type};
            if (name == "m_reflectedTypeCache") return {attribute_type, Tag::RuntimeCache};
        }
        if (item.tag == Tag::RuntimeCache && item.bits == attribute_type &&
            nested_runtime(owner, "RuntimeTypeCache") && name == "m_isGlobal") return {};
        if (item.tag == Tag::Argument && named(owner, reflection_ns, "CustomAttributeTypedArgument") &&
            name == "_value") return {item.bits, Tag::ArgumentBox};
        if (item.tag == Tag::Iterator) {
            if (named(owner, "System", "SZGenericArrayEnumeratorBase")) {
                if (name == "_index") return iterator_index;
                if (name == "_endIndex") return iterator_end;
            }
            if (named(owner, "System", "SZGenericArrayEnumerator`1") && name == "_array")
                return iterator_array;
        }
        throw StorageError{5, "unsupported default metadata field"};
    };
    const auto attribute_store = [&](uint32_t owner, std::string_view name, Cell self, Cell value) {
        if (self.tag == Tag::Attribute && self.bits == attribute_type && owner == attribute_type) {
            reject((name == "_date" && value.tag == Tag::Date && kind == Kind::DateTime) ||
                   (name == "_dec" && value.tag == Tag::Decimal && kind == Kind::Decimal));
            attribute_value = value;
            return;
        }
        if (named(owner, "System", "DateTime") && name == "_dateData" && value.tag == Tag::Number) {
            reference(self) = {value.bits, Tag::Date};
            return;
        }
        if (named(owner, "System", "Decimal") && value.tag == Tag::Number) {
            auto& number = reference(self);
            if (name == "_lo64") number = {value.bits, Tag::Decimal};
            else if (name == "_hi32" && number.tag == Tag::Decimal)
                number.upper = (number.upper & ~uint64_t{UINT32_MAX}) | (value.bits & UINT32_MAX);
            else if (name == "_flags" && number.tag == Tag::Decimal)
                number.upper = (number.upper & UINT32_MAX) | (value.bits << 32);
            else reject(false);
            return;
        }
        if (named(owner, "System", "SZGenericArrayEnumeratorBase") && value.tag == Tag::Number) {
            if (self.tag == Tag::Address) reference(self) = {1, Tag::Iterator};
            else reject(self.tag == Tag::Iterator);
            if (name == "_index") {
                iterator_index = value;
                if (using_empty) statics.empty_index = static_cast<uint32_t>(value.bits);
            } else if (name == "_endIndex") iterator_end = value;
            else reject(false);
            return;
        }
        if (named(owner, "System", "SZGenericArrayEnumerator`1") && name == "_array" &&
            reference(self).tag == Tag::Iterator &&
            (initializing_empty ? value.tag == Tag::Null : value.tag == Tag::Records)) {
            iterator_array = value;
            return;
        }
        throw StorageError{5, "unsupported default metadata field write"};
    };
