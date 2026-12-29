#ifndef NOVACLR_VM_TYPED_VALUES_H
#define NOVACLR_VM_TYPED_VALUES_H

#include "vm/typed/storage.h"
#include "vm/typed/value_layout.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace novaclr::vm::typed {

// Non-owning ID from the current executor's object, string, delegate or value pool.
struct ValueReference {
    uint32_t bits = 0;
    Kind kind = Kind::Null;
};

// Per invocation. IDs are neither object references nor type tokens. Zero is
// an unmaterialized default; the executor must create a receiver before writes.
class ValuePool final {
public:
    explicit ValuePool(const Plan& plan) : plan_(plan) {}
    ValuePool(const ValuePool&) = delete;
    ValuePool& operator=(const ValuePool&) = delete;

    void validate(uint32_t type_token);
    const ValueLayout& layout_of(uint32_t type_token);
    uint32_t size_of(uint32_t type_token);
    uint32_t create(uint32_t type_token);
    uint32_t clone(uint32_t id);
    uint32_t box(uint32_t id);
    uint32_t type(uint32_t id) const;
    void copy_into(uint32_t destination, uint32_t source);
    int32_t read_i32(uint32_t id, uint32_t field);
    void write_i32(uint32_t id, uint32_t field, int32_t value);
    // Raw little-endian field bits. Reads zero-extend and writes truncate.
    uint64_t read_bits(uint32_t id, uint32_t field);
    void write_bits(uint32_t id, uint32_t field, uint64_t bits);
    ValueReference read_ref(uint32_t id, uint32_t field);
    ValueReference inspect_ref(uint32_t id, uint32_t field);
    void write_ref(uint32_t id, uint32_t field, ValueReference value);
    uint32_t read_span_index(uint32_t id, uint32_t field);
    void write_span_index(uint32_t id, uint32_t field, uint32_t index);
    void append_span_indices(const std::set<uint32_t>& owners, std::vector<uint32_t>& out) const;
    bool is_byref_like(uint32_t type_token);
    uint32_t read_value(uint32_t id, uint32_t field);
    void write_value(uint32_t id, uint32_t field, uint32_t source);
    uint32_t field_address(uint32_t id, uint32_t field);
    // A managed interior reference keeps the whole containing value (or
    // array) alive. Resolve all aliases to one owner before scanning.
    uint32_t root_owner(uint32_t id) const;
    void append_roots(uint32_t owner, std::vector<gc::Ref>& roots, std::set<uint32_t>& delegates) const;
    void append_roots(std::set<uint32_t> owners, std::vector<gc::Ref>& roots,
                      std::set<uint32_t>& delegates, std::set<uint32_t>* weak = nullptr) const;
    // Arrays are invocation-local. Only the checked element address is a
    // value ID. Clone it for a by-value load, copy_into it for a store.
    uint32_t new_array(uint32_t type_token, int32_t length);
    uint32_t clone_array(uint32_t id);
    void copy_array(uint32_t source, int32_t start, uint32_t destination, int32_t target, int32_t count);
    void clear_array(uint32_t id, int32_t index, int32_t count);
    // VM boundary for GC-containing value arrays. Offsets and length are byte
    // counts, and a zero source encodes the all-zero stind.i operation.
    void transfer_root_words(uint32_t target, size_t to, uint32_t source, size_t from, size_t bytes);
    int32_t array_length(uint32_t id) const;
    uint32_t array_element_type(uint32_t id) const;
    uint32_t element_address(uint32_t id, int32_t index) const;

private:
    friend class LinkedValueArray;
    friend class StaticValueSlots;
    friend class StaticStructRoots;
    friend class StructArrayBoxes;
    uint32_t new_box(uint32_t type_token);
    struct Record {
        const ValueLayout* layout;
        uint32_t page;
        uint32_t offset;
    };
    struct Array {
        const ValueLayout* layout;
        uint32_t page;
        uint32_t first;
        int32_t length;
    };

    const ValueLayout& layout(uint32_t token);
    Record record(uint32_t id) const;
    const Array& array(uint32_t id) const;
    enum class Access { Scalar, Nested, Reference, Span };
    const ValueMember& member(uint32_t id, uint32_t field, Access access);
    uint64_t load(uint32_t id, const ValueMember& slot);
    void store(uint32_t id, const ValueMember& slot, uint64_t bits);
    uint8_t* data(uint32_t id);
    uint32_t append(Record value);
    void copy(uint8_t* destination, uint32_t token, size_t size, uint32_t source);
    void charge(size_t bytes);
    ValueReference decode_reference(uint64_t bits) const;
    uint64_t encode_reference(ValueReference value);

    const Plan& plan_;
    std::map<uint32_t, ValueLayout> layouts_;
    std::vector<Record> records_;
    // Box allocations append fresh records in strictly increasing ID order.
    std::vector<uint32_t> boxes_;
#if UINTPTR_MAX == UINT32_MAX
    std::map<uint64_t, uint32_t> reference_ids_;
    std::vector<ValueReference> references_;
#endif
    std::vector<Array> arrays_;
    static constexpr uint32_t element_tag = 0x40000000u;
    static constexpr uint32_t array_tag = 0x80000000u;
    uint32_t next_element_ = element_tag + 1;
    std::vector<std::vector<uint8_t>> pages_;
    std::map<std::array<uint32_t, 3>, uint32_t> addresses_;
    std::map<uint32_t, uint32_t> alias_owners_;
    static constexpr uint32_t page_size = 4096;
    uint32_t active_page_ = 0;
    uint32_t used_ = page_size;
    size_t remaining_ = 16 * 1024 * 1024;
};

}  // namespace novaclr::vm::typed

#endif
