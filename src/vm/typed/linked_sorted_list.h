#ifndef NOVACLR_VM_TYPED_LINKED_SORTED_LIST_H
#define NOVACLR_VM_TYPED_LINKED_SORTED_LIST_H

#include "gc/heap.h"
#include "interp/execute.h"
#include "vm/typed/linked_list_item.h"
#include "vm/typed/linked_scalar.h"
#include "vm/typed/list_value.h"
#include "vm/typed/strings.h"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace novaclr::vm::typed {

enum class SortedListVariant : uint8_t {
    IntInt = 0,
    IntString = 1,
    StringInt = 2,
};

// Non-zero Value::index tags distinguishing SortedList<TKey, TValue>.KeyList
// and ValueList views carried through IList<int> / IList<string> slots.
inline constexpr uint32_t sorted_list_view_tag_base = 0x534c0001u;
inline constexpr uint32_t sorted_list_view_int_int_keys = 0x534c0001u;
inline constexpr uint32_t sorted_list_view_int_int_values = 0x534c0002u;
inline constexpr uint32_t sorted_list_view_int_str_keys = 0x534c0003u;
inline constexpr uint32_t sorted_list_view_int_str_values = 0x534c0004u;
inline constexpr uint32_t sorted_list_view_str_int_keys = 0x534c0005u;
inline constexpr uint32_t sorted_list_view_str_int_values = 0x534c0006u;
inline constexpr uint32_t sorted_list_view_tag_last = 0x534c0006u;

inline constexpr bool is_sorted_list_view(uint32_t index) noexcept {
    return index >= sorted_list_view_tag_base && index <= sorted_list_view_tag_last;
}

inline constexpr uint32_t sorted_list_view_tag(SortedListVariant variant, bool values) noexcept {
    return sorted_list_view_tag_base + static_cast<uint32_t>(variant) * 2u + (values ? 1u : 0u);
}

inline constexpr SortedListVariant sorted_list_view_variant(uint32_t tag) noexcept {
    return static_cast<SortedListVariant>((tag - sorted_list_view_tag_base) / 2u);
}

inline constexpr bool sorted_list_view_is_values(uint32_t tag) noexcept {
    return ((tag - sorted_list_view_tag_base) & 1u) != 0u;
}

inline constexpr Kind sorted_list_variant_kind(SortedListVariant variant) noexcept {
    switch (variant) {
    case SortedListVariant::IntInt: return Kind::IntSortedList;
    case SortedListVariant::IntString: return Kind::IntStringSortedList;
    case SortedListVariant::StringInt: return Kind::StringIntSortedList;
    }
    return Kind::Void;
}

// Invocation-owned pool for reference-bearing SortedList<TKey, TValue>
// instances (SortedList<int, string> and SortedList<string, int>) and cached
// KeyList / ValueList view handles across all three supported variants.
class RefSortedLists final {
public:
    static constexpr uint32_t item_limit = 1u << 20;

    struct Entry {
        bool string_keys = false;
        std::vector<int32_t> ints;
        uint32_t refs = 0;  // Storage::object_array GC ref, 0 when capacity == 0.
        uint32_t count = 0;
        uint32_t capacity = 0;
        uint32_t version = 0;
        uint32_t key_view = 0;
        uint32_t value_view = 0;
    };

    struct View {
        SortedListVariant variant = SortedListVariant::IntInt;
        bool is_values = false;
        uint32_t owner_id = 0;
    };

    uint32_t allocate(bool string_keys);
    Entry& entry(uint32_t id);
    const Entry& entry(uint32_t id) const;

    uint32_t get_or_create_view(SortedListVariant variant, uint32_t owner_id, bool is_values);
    uint32_t get_cached_view(SortedListVariant variant, uint32_t owner_id, bool is_values) const;
    uint32_t create_view(SortedListVariant variant, uint32_t owner_id, bool is_values);
    void set_cached_view(SortedListVariant variant, uint32_t owner_id, bool is_values, uint32_t view_id);
    const View& view(uint32_t view_id) const;

    void account_capacity(uint32_t old_cap, uint32_t new_cap);
    void append_roots(uint32_t id, std::vector<gc::Ref>& roots) const;
    void append_view_roots(uint32_t view_id, std::vector<gc::Ref>& roots) const;

private:
    std::deque<Entry> entries_;
    std::vector<View> views_;
    std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> int_int_views_;
    uint32_t allocated_ = 0;
};

// Compiled real-IL plan for System.Collections.Generic.SortedList<TKey, TValue>
// (and its nested KeyList / ValueList views) executing original .NET 10.0.14
// System.Collections.dll and System.Private.CoreLib.dll IL.
class LinkedSortedList final {
public:
    struct TraceEvent {
        const Image* caller_image = nullptr;
        const Method* caller = nullptr;
        const Instruction* site = nullptr;
        const Image* callee_image = nullptr;
        const Method* callee = nullptr;
        const char* event = nullptr;
    };

    struct Trace {
        std::vector<TraceEvent> events;
        void clear() { events.clear(); }
        void push(const Image* cimg, const Method* caller, const Instruction* site,
                  const Image* timg, const Method* callee, const char* ev) {
            events.push_back({cimg, caller, site, timg, callee, ev});
        }
    };

    struct ExceptionInfo {
        const char* type = nullptr;
        std::u16string parameter;
        std::u16string message;
        bool has_actual = false;
        int32_t actual_i32 = 0;
        bool param_only = false;
    };

    struct Runtime {
        IntLists& int_lists;
        RefSortedLists& ref_lists;
        Storage& storage;
        StringPool& strings;
        uint32_t out_bits = 0;
        Kind out_kind = Kind::Void;
        bool has_out = false;
        uint32_t return_view_tag = 0;
        ExceptionInfo exception{};
    };

    // Concrete SortedList<TKey, TValue> member plan (ctor or method).
    LinkedSortedList(const Module& collections, const Module& core,
                     SortedListVariant variant, uint32_t method_token);

    // Shared IList<T> / ICollection<T> interface view dispatch plan covering
    // KeyList and ValueList for every variant whose view exposes `element_tag`
    // (8 = Int32, 14 = String).
    LinkedSortedList(const Module& collections, const Module& core,
                     uint8_t element_tag, std::string_view interface_method_name,
                     uint32_t parameter_count);

    ~LinkedSortedList() = default;

    bool is_view_dispatch() const noexcept { return is_view_; }
    bool constructs() const noexcept { return constructs_; }
    SortedListVariant variant() const noexcept { return variant_; }
    uint8_t view_element() const noexcept { return view_element_; }
    const Signature& signature() const noexcept { return signature_; }
    Type receiver() const noexcept { return receiver_; }
    const Image& image() const noexcept { return *collections_image_; }
    const Method& target() const noexcept { return *root_method_; }
    const Method& view_target(uint32_t view_tag) const;
    size_t bytes() const noexcept;

    [[nodiscard]] interp::Result execute(Runtime& runtime, uint32_t receiver_id,
                                         const std::array<uint32_t, 3>& args,
                                         const interp::Options& options = {},
                                         Trace* trace = nullptr) const;

    [[nodiscard]] interp::Result execute_view(Runtime& runtime, uint32_t view_id,
                                              uint32_t view_tag,
                                              const std::array<uint32_t, 3>& args,
                                              const interp::Options& options = {},
                                              Trace* trace = nullptr) const;

private:
    struct Impl;
    std::shared_ptr<const Impl> impl_;
    bool is_view_ = false;
    bool constructs_ = false;
    SortedListVariant variant_ = SortedListVariant::IntInt;
    uint8_t view_element_ = 0;
    Signature signature_;
    Type receiver_;
    const Image* collections_image_ = nullptr;
    const Method* root_method_ = nullptr;
};

}  // namespace novaclr::vm::typed

#endif
