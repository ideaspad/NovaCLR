#ifndef NOVACLR_VM_TYPED_XML_VALUE_H
#define NOVACLR_VM_TYPED_XML_VALUE_H

#include "vm/typed/convert_value.h"

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace novaclr::vm::typed {

constexpr uint32_t xml_value_base = 0x30000;
bool bind_xml_value(const BindingRequest& request, Call& result);
// A nonzero return delegates a checked primitive conversion to the invariant
// Convert path. XML-only operations set result and return zero.
uint32_t xml_value(const Call& call, const ConvertArgument* args, StringPool& strings,
                   DecimalValues& decimals, ConvertResult& result);

constexpr uint32_t xml_settings_count = 87;
bool xml_disposable(Type type);
bool xml_settings_assignable(uint32_t expected, uint32_t actual);
Type xml_settings_type(const Module& module, uint32_t row);

class Builders;
class ArrayViews;
class GuidValues;
namespace io_record { class Readers; class Writers; class MemoryStreams; }
struct XmlInput {
    io_record::Readers& readers;
    Bytes& bytes;
    Chars& chars;
    Storage& storage;
    DecimalValues& decimals;
    io_record::Writers& writers;
    Builders& builders;
    ArrayViews& arrays;
    io_record::MemoryStreams& streams;
    GuidValues& guids;
    uint32_t fifth = 0, sixth = 0;
};

// A VM invocation owns its settings, including clones and the read-only Max quotas.
class XmlSettingsValues {
public:
    void dispose_xml(uint32_t id, StringPool& strings, XmlInput input);
    uint32_t conversion_text(const Call& call, uint32_t id, StringPool& strings);
    struct JsonConfig {
        uint32_t depth = 0;
        uint32_t number = 0;
        bool trailing = false;
        bool duplicates = true;
        bool comments = false;
        bool indent = false;
        char16_t character = u' ';
        uint32_t width = 2;
        uint32_t newline = 0;
    };
    JsonConfig json_config(uint32_t id, bool freeze = true);
    uint32_t json_policy(uint32_t id, bool dictionary, bool write, uint32_t policy);
    uint64_t invoke(const Call& call, uint32_t receiver, uint64_t first, uint64_t second,
                    StringPool& strings, uint32_t third, uint32_t fourth, XmlInput input);

private:
    class Tree;
    class Output;
    struct ReaderSource {
        uint32_t id, stream, quotas;
    };
    std::vector<ReaderSource> sources_;
    uint32_t unwrap(uint32_t id, uint32_t wrapper) const;
    uint64_t dictionary(const Call& call, uint32_t id, uint64_t first, uint32_t second,
                        uint32_t third, uint32_t fourth, StringPool& strings, XmlInput input);
    struct Mapping {
        uint32_t prefix, uri;
        bool pending;
    };
    struct Frame {
        uint32_t prefix = 0, local = 0, lang = 0, space = 0;
        bool mixed = false;
        std::vector<Mapping> bindings;
        std::vector<std::pair<uint32_t, uint32_t>> keys;
    };
    struct OutputState {
        uint32_t settings = 0, target = 0, phase = 0, roots = 0;
        uint32_t attr_prefix = 0, attr_name = 0, indent = 2;
        uint32_t carry = 0, carry_bytes = 0;
        bool builder = false, legacy = false, namespaces = true;
        bool stream = false, compact = false, preamble = false;
        bool declared = false, in_document = false, ended = false, doc_type = false;
        char16_t quote = u'"', indent_char = u' ';
        std::u16string pending, special;
        std::vector<Frame> elements;
    };
    std::vector<OutputState> outputs_;
    std::vector<std::vector<uint32_t>> selections_;
    size_t selection_budget_ = 0x10000;
    size_t query_budget_ = 0x400000;
    size_t remaining_output_ = 0x100000;
    size_t remaining_attributes_ = 8192;
    struct AtomEntry { uint32_t table, word; };
    struct Declaration { uint32_t manager, depth, prefix, uri; };
    std::vector<AtomEntry> atoms_;
    std::vector<Declaration> declarations_;
    uint32_t atom(uint32_t table, uint32_t value, bool create, StringPool& strings);
    uint32_t namespace_operation(const Call& call, uint32_t id, uint32_t a, uint32_t b,
                                 StringPool& strings);
    struct Record {
        uint32_t owner;
        std::array<uint64_t, 24> fields{};
        std::array<uint32_t, 2> naming{};
    };
    Record defaults(uint32_t owner, StringPool& strings) const;
    Record& get(uint32_t id, uint32_t owner);
    uint32_t add(Record value);
    std::array<uint32_t, 3> json_presets_{};
    uint32_t max_quotas_ = 0;
    uint32_t empty_word_ = 0;
    std::vector<Record> values_;
};

}  // namespace novaclr::vm::typed
#endif
