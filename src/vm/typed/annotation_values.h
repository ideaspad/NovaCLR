#ifndef NOVACLR_VM_TYPED_ANNOTATION_VALUES_H
#define NOVACLR_VM_TYPED_ANNOTATION_VALUES_H

#include "vm/typed/annotation_text.h"
#include "vm/typed/reflection_property.h"

#include <deque>
#include <map>

namespace novaclr::vm::typed::annotations {

template<class Value>
class Records {
    struct Record {
        Value instance{};
        uint32_t display = 0;
        uint32_t member = 0;
        uint32_t message = 0;
        uint32_t members = 0;
        uint32_t names_view = 0;
    };
    struct Check {
        Rule kind;
        int32_t first;
        int32_t second;
        Settings& settings;
    };

    std::deque<Record> records_;
    std::map<uint32_t, Settings> options_;
    using Bag = std::vector<std::pair<Value, Value>>;
    std::map<uint32_t, Bag> bags_;
    size_t entries_ = 0;
    std::vector<std::vector<uint32_t>> arrays_;
    size_t slots_ = 0;

    static Rule lookup(const Plan& plan, uint32_t token) {
        const auto it = plan.validation_rules.find(token);
        if (it == plan.validation_rules.end()) throw StorageError{5, "unsupported validation attribute"};
        return static_cast<Rule>(it->second);
    }

    Check check(uint32_t id, const Attributes& attrs, const Plan& plan) {
        if (!id) throw Error{"System.NullReferenceException"};
        uint32_t first = 0, second = 0;
        const auto owner = attrs.validation_inputs(id, first, second);
        return {lookup(plan, owner), static_cast<int32_t>(first), static_cast<int32_t>(second), options_[id]};
    }

    uint32_t store(Record record) {
        if (records_.size() >= 16384) throw StorageError{7, "validation record limit"};
        records_.push_back(record);
        return static_cast<uint32_t>(records_.size());
    }

    Record& at(uint32_t id) {
        if (!id) throw Error{"System.NullReferenceException"};
        if (id > records_.size()) throw StorageError{3, "invalid validation id"};
        return records_[id - 1];
    }

    static uint32_t object_type(Value value, const Storage& storage) {
        if (value.kind != Kind::Object) return static_cast<uint32_t>(value.kind);
        const auto tag = storage.type(value.bits);
        if (is_boxed_kind_tag(tag)) return static_cast<uint32_t>(boxed_kind(tag));
        return tag ? tag : static_cast<uint32_t>(Kind::Object);
    }

    static std::u16string_view primitive(uint32_t type) {
        if (!projected_kind_id(type)) throw StorageError{5, "custom validation context metadata"};
        switch (static_cast<Kind>(type)) {
        case Kind::Object: return u"Object";
        case Kind::I32: return u"Int32";
        case Kind::String: return u"String";
        case Kind::Boolean: return u"Boolean";
        default: throw StorageError{5, "unsupported validation context type"};
        }
    }

    static uint32_t display(Record& record, StringPool& strings, const Storage& storage) {
        if (!record.display) {
            if (record.member && !strings.text(record.member).empty()) record.display = record.member;
            else record.display = strings.create(primitive(object_type(record.instance, storage)));
        }
        return record.display;
    }

    static void limits(Check item, StringPool& strings) {
        auto& settings = item.settings;
        if (settings.text_limits && !settings.converted) {
            if (!item.first || !item.second) throw Error{"System.InvalidOperationException"};
            if (!parse_integer(strings.text(static_cast<uint32_t>(item.first)), settings.minimum) ||
                !parse_integer(strings.text(static_cast<uint32_t>(item.second)), settings.maximum))
                throw Error{"System.ArgumentException"};
        }
        if (settings.minimum > settings.maximum || (settings.minimum == settings.maximum &&
            (settings.exclude_min || settings.exclude_max))) throw Error{"System.InvalidOperationException"};
        settings.converted = true;
    }

    static void check_custom(const Settings& settings, const StringPool& strings) {
        if (settings.data_type) return;
        if (settings.custom) {
            for (const auto c : strings.text(settings.custom))
                if (!char_value(CharOp::IsWhiteSpace, c)) return;
        }
        throw Error{"System.InvalidOperationException"};
    }

    static uint32_t data_type(Check item) {
        if (item.kind == Rule::Email) return 10;
        if (item.kind == Rule::Url) return 12;
        if (item.kind == Rule::Extensions) return 16;
        return item.settings.data_type;
    }

    template<class Equal>
    static bool valid(Check item, Value input, StringPool& strings, Storage& storage, const Equal& equal) {
        const auto kind = item.kind;
        const auto low = item.first;
        const auto high = item.second;
        if ((kind == Rule::StringLength && (high < 0 || high > low)) ||
            (kind == Rule::Length && (low < 0 || high < low)) ||
            (kind == Rule::MinLength && low < 0) || (kind == Rule::MaxLength && (low == 0 || low < -1)))
            throw Error{"System.InvalidOperationException"};
        if (kind == Rule::Range) limits(item, strings);
        if (kind == Rule::DataType) {
            check_custom(item.settings, strings);
            return true;
        }
        if (kind == Rule::Allowed || kind == Rule::Denied) {
            const auto id = item.settings.values;
            const auto count = storage.length(id);
            for (int32_t i = 0; i < count; ++i) {
                const auto entry = storage.object_element(id, i);
                if (equal(Value{entry.bits, entry.kind}, input)) return kind == Rule::Allowed;
            }
            return kind == Rule::Denied;
        }
        if (!input.bits) return kind != Rule::Required;
        const bool is_text = input.kind == Kind::String;
        const auto text = is_text ? std::u16string_view(strings.text(input.bits)) : std::u16string_view();
        switch (kind) {
        case Rule::Required:
            if (high || !is_text) return true;
            for (const auto c : text) if (!char_value(CharOp::IsWhiteSpace, c)) return true;
            return false;
        case Rule::MinLength: case Rule::MaxLength: case Rule::Length: case Rule::StringLength: {
            int32_t length = 0;
            if (is_text) length = static_cast<int32_t>(text.size());
            else if (kind != Rule::StringLength && input.kind == Kind::Array)
                length = storage.length(input.bits);
            else if (kind != Rule::StringLength && input.kind == Kind::StringArray)
                length = strings.array_length(input.bits);
            else throw Error{"System.InvalidCastException"};
            if (kind == Rule::StringLength) return length >= high && length <= low;
            if (kind == Rule::MinLength) return length >= low;
            if (kind == Rule::MaxLength) return low == -1 || length <= low;
            return length >= low && length <= high;
        }
        case Rule::Range: {
            const auto& s = item.settings;
            int32_t n = 0;
            if (is_text) {
                if (text.empty()) return true;
                if (!parse_integer(text, n)) {
                    if (s.text_limits) throw Error{"System.ArgumentException", u"value"};
                    return false;
                }
            } else if (input.kind == Kind::Object &&
                       object_type(input, storage) == static_cast<uint32_t>(Kind::I32)) {
                n = storage.unbox(input.bits);
            } else if (input.kind == Kind::Object && !s.text_limits &&
                       object_type(input, storage) == static_cast<uint32_t>(Kind::Boolean)) {
                n = storage.unbox(input.bits, Kind::Boolean);
            } else return false;
            return (s.exclude_min ? n > s.minimum : n >= s.minimum) &&
                   (s.exclude_max ? n < s.maximum : n <= s.maximum);
        }
        case Rule::Email: return is_text && valid_email(text);
        case Rule::Url: return is_text && valid_url(text);
        case Rule::Base64: return is_text && valid_base64(text);
        case Rule::Extensions: return is_text && valid_extension(text, item.settings, strings);
        default: throw StorageError{5, "unsupported validation rule"};
        }
    }

    static uint32_t format(Check item, uint32_t label, StringPool& strings) {
        const auto& s = item.settings;
        if (s.resource || s.resource_type) {
            if (!s.resource || !s.resource_type || s.message) throw Error{"System.InvalidOperationException"};
            throw StorageError{5, "resource-backed validation message"};
        }
        std::array<std::u16string, 3> args{};
        if (label) args[0] = strings.text(label);
        std::u16string_view message = preset(item.kind);
        size_t count = 1;
        switch (item.kind) {
        case Rule::Required: message = u"The {0} field is required."; break;
        case Rule::StringLength:
            if (item.second < 0 || item.second > item.first) throw Error{"System.InvalidOperationException"};
            message = item.second
                ? u"The field {0} must be a string with a minimum length of {2} and a maximum length of {1}."
                : u"The field {0} must be a string with a maximum length of {1}.";
            args[1] = number(item.first);
            args[2] = number(item.second);
            count = 3;
            break;
        case Rule::MinLength: case Rule::MaxLength:
            message = item.kind == Rule::MinLength
                ? u"The field {0} must be a string or array type with a minimum length of '{1}'."
                : u"The field {0} must be a string or array type with a maximum length of '{1}'.";
            args[1] = number(item.first);
            count = 2;
            break;
        case Rule::Length:
            message = u"The field {0} must be a string or collection type with a minimum length of '{1}' and maximum length of '{2}'.";
            args[1] = number(item.first);
            args[2] = number(item.second);
            count = 3;
            break;
        case Rule::Range:
            limits(item, strings);
            message = s.exclude_min ? (s.exclude_max
                ? u"The field {0} must be between {1} exclusive and {2} exclusive."
                : u"The field {0} must be between {1} exclusive and {2}.") : (s.exclude_max
                ? u"The field {0} must be between {1} and {2} exclusive."
                : u"The field {0} must be between {1} and {2}.");
            args[1] = number(s.minimum);
            args[2] = number(s.maximum);
            count = 3;
            break;
        case Rule::Extensions:
            args[1] = extension_list(s, strings);
            count = 2;
            break;
        default: break;
        }
        if (s.message) message = strings.text(s.message);
        if (message.empty()) throw Error{"System.InvalidOperationException"};
        return substitute(message, args, count, strings);
    }

    Value create(const Call& call, const std::vector<Value>& args, StringPool& strings,
                 Attributes& attrs, const Plan& plan) {
        Record record;
        if (call.owner == context) {
            if (!args[0].bits) throw Error{"System.ArgumentNullException", u"instance"};
            record.instance = args[0];
            if (args.size() == 4) {
                record.display = args[1].bits;
                if (!record.display) throw Error{"System.ArgumentNullException", u"displayName"};
                if (strings.text(record.display).empty()) throw Error{"System.ArgumentException", u"displayName"};
            }
            if (args.size() > 2 && args[args.size() - 2].bits)
                throw StorageError{5, "validation context service input"};
            if (args.size() > 1 && args.back().bits) {
                const auto id = store(record);
                const auto& source = bags_[args.back().bits];
                if (source.size() > 65536 - entries_) throw StorageError{7, "validation items limit"};
                entries_ += source.size();
                bags_[id] = source;
                return {id, Kind::Validation};
            }
        } else if (call.owner == result) {
            record.message = args[0].bits;
            if (args.size() == 2 && args[1].bits) {
                if (args[1].kind == Kind::StringArray) record.members = args[1].bits;
                else record.members = at(args[1].bits).members;
            }
        } else {
            auto ctor = call;
            ctor.builtin = Builtin::AttributeCtor;
            ctor.id = static_cast<uint32_t>(attribute_detail::Family::Validation);
            const auto kind = lookup(plan, call.owner.token);
            const auto offset = args.size() == 3 ? 1u : 0u;
            if (offset) {
                if (!args[0].bits) throw Error{"System.ArgumentNullException", u"type"};
                if (properties::identity(plan, args[0].bits) != static_cast<uint32_t>(Kind::I32))
                    throw StorageError{5, "non-Int32 validation range"};
            }
            if ((kind == Rule::Allowed || kind == Rule::Denied) && !args[0].bits)
                throw Error{"System.ArgumentNullException", u"values"};
            const auto id = attrs.create(ctor, args.empty() ? 0 : args[offset].bits,
                                         args.size() < 2 ? 0 : args[offset + 1].bits);
            auto& s = options_[id];
            if (kind == Rule::DataType) {
                if (call.signature.parameters[0].kind == Kind::String) s.custom = args[0].bits;
                else s.data_type = args[0].bits;
            }
            if (kind == Rule::Allowed || kind == Rule::Denied) s.values = args[0].bits;
            if (kind == Rule::Range) {
                s.text_limits = offset != 0;
                if (!s.text_limits) { s.minimum = args[0].integer(); s.maximum = args[1].integer(); }
            }
            return {id, Kind::Attribute};
        }
        return {store(record), Kind::Validation};
    }

    Value failure(Check item, Record& c, StringPool& strings, const Storage& storage) {
        Record record;
        record.message = format(item, display(c, strings, storage), strings);
        if (c.member) {
            record.members = strings.new_array(1);
            strings.set_element(record.members, 0, c.member);
        }
        return {store(record), Kind::Validation};
    }

    template<class Equal>
    Value validator(const Call& call, const std::vector<Value>& args, StringPool& strings, Storage& storage,
                    const Attributes& attrs, const Plan& plan, const Equal& equal) {
        const auto op = static_cast<Op>(call.id);
        if (!args[1].bits) throw Error{"System.ArgumentNullException", u"validationContext"};
        auto& c = at(args[1].bits);
        const auto input = args[0];
        if (op == Op::ValidateValue) {
            const auto rules = args.back().bits;
            if (!rules) throw Error{"System.ArgumentNullException", u"validationAttributes"};
            const auto& chain = arrays_.at(rules - 1);
            // RequiredAttribute has priority, regardless of its position.
            for (const bool required : {true, false}) {
                for (const auto id : chain) {
                    const auto item = check(id, attrs, plan);
                    if ((item.kind == Rule::Required) != required || valid(item, input, strings, storage, equal)) continue;
                    const auto message = format(item, display(c, strings, storage), strings);
                    if (call.signature.result.kind == Kind::Void)
                        throw Error{"System.ComponentModel.DataAnnotations.ValidationException", nullptr, message};
                    return Value::number(0);
                }
            }
        } else if (op == Op::ValidateObject) {
            if (!input.bits) throw Error{"System.ArgumentNullException", u"instance"};
            if (input.bits != c.instance.bits || input.kind != c.instance.kind)
                throw Error{"System.ArgumentException", u"instance"};
            // Only known framework types with no declared validation attributes.
            primitive(object_type(c.instance, storage));
        } else {
            if (!c.member || strings.text(c.member).empty())
                throw Error{"System.ArgumentNullException", u"propertyName"};
            const auto type = object_type(c.instance, storage);
            primitive(type);
            if (type != static_cast<uint32_t>(Kind::String) || strings.text(c.member) != u"Length")
                throw Error{"System.ArgumentException", u"propertyName"};
            if (!input.bits || object_type(input, storage) != static_cast<uint32_t>(Kind::I32))
                throw Error{"System.ArgumentException", u"value"};
        }
        return Value::number(1);
    }

public:
    uint32_t new_array(int32_t n) {
        if (n < 0) throw StorageError{6, "System.OverflowException"};
        if (arrays_.size() >= 16384 || static_cast<size_t>(n) > 65536 - slots_)
            throw StorageError{7, "validation rules limit"};
        slots_ += static_cast<size_t>(n);
        arrays_.emplace_back(static_cast<size_t>(n), 0);
        return static_cast<uint32_t>(arrays_.size());
    }

    uint32_t length(uint32_t id) const { return static_cast<uint32_t>(arrays_.at(id - 1).size()); }

    uint32_t& slot(uint32_t id, int32_t index) {
        if (index < 0 || static_cast<uint32_t>(index) >= length(id))
            throw StorageError{6, "System.IndexOutOfRangeException"};
        return arrays_[id - 1][index];
    }

    template<class Roots>
    void retain_values(Value value, Roots& roots) const {
        const auto retain = [&](uint32_t id) {
            const auto entry = options_.find(id);
            if (entry != options_.end() && entry->second.values) roots.push_back(entry->second.values);
        };
        if (value.kind == Kind::Attribute) retain(value.bits);
        else for (const auto id : arrays_.at(value.bits - 1)) retain(id);
    }

    template<class Visit>
    void visit(uint32_t id, const Visit& add) {
        add(at(id).instance);
        if (const auto bag = bags_.find(id); bag != bags_.end()) {
            for (const auto& item : bag->second) {
                add(item.first);
                add(item.second);
            }
        }
    }

    template<class Equal>
    Value dictionary(Op op, uint32_t id, const std::vector<Value>& args, const Equal& equal) {
        auto& bag = bags_[id];
        if (op == Op::ItemCount) return {static_cast<uint32_t>(bag.size()), Kind::I32};
        if (op == Op::ReadOnly) return Value::number(0);
        if (op == Op::Clear) { bag.clear(); return {}; }
        if (!args.at(0).bits) throw Error{"System.ArgumentNullException", u"key"};
        auto it = std::find_if(bag.begin(), bag.end(), [&](const auto& item) { return equal(item.first, args[0]); });
        if (op == Op::ItemContains) return Value::number(it != bag.end());
        if (op == Op::ItemRemove) {
            if (it == bag.end()) return Value::number(0);
            bag.erase(it);
            return Value::number(1);
        }
        if (op == Op::ItemGet) {
            if (it == bag.end()) throw Error{"System.Collections.Generic.KeyNotFoundException"};
            return it->second;
        }
        if (op != Op::ItemAdd && op != Op::ItemSet) throw StorageError{3, "invalid validation item operation"};
        if (it == bag.end()) {
            if (entries_ >= 65536) throw StorageError{7, "validation items limit"};
            ++entries_;
            bag.emplace_back(args[0], args.at(1));
        } else if (op == Op::ItemAdd) throw Error{"System.ArgumentException"};
        else it->second = args.at(1);
        return {};
    }

    uint32_t name_array(uint32_t id) { return at(id).members; }

    int32_t name_count(uint32_t id, StringPool& strings) {
        const auto array = at(id).members;
        return array ? strings.array_length(array) : 0;
    }

    uint32_t describe(uint32_t id, StringPool& strings) {
        const auto message = at(id).message;
        return message ? message : strings.create(u"System.ComponentModel.DataAnnotations.ValidationResult");
    }

    template<class Equal>
    Value invoke(const Call& call, uint32_t id, const std::vector<Value>& args, StringPool& strings,
                 Storage& storage, Attributes& attrs, const Plan& plan, const Equal& equal) {
        const auto op = static_cast<Op>(call.id);
        if (op == Op::Create) return create(call, args, strings, attrs, plan);
        if (op >= Op::NameAny && op <= Op::NameLastDefault) {
            const auto input = args.at(0);
            if (!input.bits) throw Error{"System.ArgumentNullException", u"source"};
            const auto array = input.kind == Kind::StringArray ? input.bits : at(input.bits).members;
            const auto count = array ? strings.array_length(array) : 0;
            if (op == Op::NameAny) return Value::number(count > 0);
            if (!count) {
                if (op == Op::NameFirst || op == Op::NameLast) throw Error{"System.InvalidOperationException"};
                return {0, Kind::String};
            }
            const bool last = op == Op::NameLast || op == Op::NameLastDefault;
            return {strings.element(array, last ? count - 1 : 0), Kind::String};
        }
        if (!call.signature.instance) return validator(call, args, strings, storage, attrs, plan, equal);
        const auto arg = args.empty() ? Value{} : args.front();
        if (call.owner.kind == Kind::Validation) {
            auto& item = at(id);
            if (call.owner == items) return dictionary(op, id, args, equal);
            switch (op) {
            case Op::Items: return {id, Kind::Validation};
            case Op::Instance: return item.instance;
            case Op::ObjectType: return {object_type(item.instance, storage), Kind::RuntimeType};
            case Op::Display: return {display(item, strings, storage), Kind::String};
            case Op::SetDisplay:
                if (!arg.bits || strings.text(arg.bits).empty()) throw Error{"System.ArgumentNullException", u"value"};
                item.display = arg.bits;
                break;
            case Op::Member: return {item.member, Kind::String};
            case Op::SetMember: item.member = arg.bits; break;
            case Op::Service: return {0, Kind::Object}; // constructors accept only a null provider
            case Op::Describe: return {describe(id, strings), Kind::String};
            case Op::Message: return {item.message, Kind::String};
            case Op::SetMessage: item.message = arg.bits; break;
            case Op::Names:
                if (!item.names_view) {
                    Record view;
                    view.members = item.members;
                    item.names_view = store(view);
                }
                return {item.names_view, Kind::Validation};
            default: throw StorageError{3, "invalid validation record operation"};
            }
            return {};
        }

        const auto item = check(id, attrs, plan);
        auto& s = item.settings;
        switch (op) {
        case Op::Values: return {s.values, Kind::ObjectArray};
        case Op::DataType: return {data_type(item), Kind::I32};
        case Op::CustomDataType: return {s.custom, Kind::String};
        case Op::DataTypeName: {
            static constexpr std::u16string_view labels[] = {
                u"Custom", u"DateTime", u"Date", u"Time", u"Duration", u"PhoneNumber",
                u"Currency", u"Text", u"Html", u"MultilineText", u"EmailAddress", u"Password",
                u"Url", u"ImageUrl", u"CreditCard", u"PostalCode", u"Upload"
            };
            const auto index = data_type(item);
            if (index >= std::size(labels)) throw Error{"System.IndexOutOfRangeException"};
            if (index) return {strings.create(labels[index]), Kind::String};
            check_custom(s, strings);
            return {s.custom, Kind::String};
        }
        case Op::DisplayFormat: {
            const auto index = data_type(item);
            if (index != 2 && index != 3 && index != 6) return {0, Kind::Attribute};
            if (!s.format) {
                const auto owner = call.signature.result;
                Call constructor{{{}, {}, true}, owner, 0, Builtin::AttributeCtor,
                                 static_cast<uint32_t>(attribute_detail::Family::DisplayFormat)};
                s.format = attrs.create(constructor, 0, 0, &strings);
                const auto text = strings.create(index == 2 ? u"{0:d}" : index == 3 ? u"{0:t}" : u"{0:C}");
                attrs.set({{}, owner, 0, Builtin::AttributeSet, 2}, s.format, text, &strings);
                attrs.set({{}, owner, 0, Builtin::AttributeSet, 0}, s.format, index != 6, &strings);
            }
            return {s.format, Kind::Attribute};
        }
        case Op::Message: {
            if (s.message) return {s.message, Kind::String};
            const auto message = preset(item.kind);
            return {message.empty() ? 0 : strings.create(message), Kind::String};
        }
        case Op::SetMessage: s.message = arg.bits; break;
        case Op::Resource: return {s.resource, Kind::String};
        case Op::SetResource: s.resource = arg.bits; break;
        case Op::ResourceType: return {s.resource_type, Kind::RuntimeType};
        case Op::SetResourceType: s.resource_type = arg.bits; break;
        case Op::Extensions: return {strings.create(extensions(s, strings)), Kind::String};
        case Op::SetExtensions: s.extensions = arg.bits; break;
        case Op::Minimum: case Op::Maximum: {
            const bool first = op == Op::Minimum;
            if (s.text_limits && !s.converted)
                return {static_cast<uint32_t>(first ? item.first : item.second), Kind::String};
            return {storage.box(first ? s.minimum : s.maximum), Kind::Object};
        }
        case Op::Operand: return {static_cast<uint32_t>(Kind::I32), Kind::RuntimeType};
        case Op::Convert: return Value::number(s.convert);
        case Op::SetConvert: s.convert = arg.bits != 0; break;
        case Op::Parse: return Value::number(s.parse);
        case Op::SetParse: s.parse = arg.bits != 0; break;
        case Op::ExcludeMin: return Value::number(s.exclude_min);
        case Op::SetExcludeMin: s.exclude_min = arg.bits != 0; break;
        case Op::ExcludeMax: return Value::number(s.exclude_max);
        case Op::SetExcludeMax: s.exclude_max = arg.bits != 0; break;
        case Op::IsValid: return Value::number(valid(item, arg, strings, storage, equal));
        case Op::Format: return {format(item, arg.bits, strings), Kind::String};
        case Op::Validate: case Op::GetResult: {
            const bool use_context = call.signature.parameters[1] == context;
            const auto label = args[1].bits;
            if (use_context && !label) throw Error{"System.ArgumentNullException", u"validationContext"};
            if (valid(item, arg, strings, storage, equal)) return {0, Kind::Validation};
            if (op == Op::GetResult) return failure(item, at(label), strings, storage);
            const auto text = format(item, use_context ? display(at(label), strings, storage) : label, strings);
            throw Error{"System.ComponentModel.DataAnnotations.ValidationException", nullptr, text};
        }
        default: throw StorageError{3, "invalid validation operation"};
        }
        return {};
    }
};

}  // namespace novaclr::vm::typed::annotations
#endif
