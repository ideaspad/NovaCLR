#ifndef NOVACLR_VM_TYPED_LINKED_LIST_ITEM_H
#define NOVACLR_VM_TYPED_LINKED_LIST_ITEM_H

#include "interp/execute.h"
#include "vm/typed/linked_scalar.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace novaclr::vm::typed {

class IntLists;
class Storage;
namespace sorted_list_detail {
struct VariantPlan;
}

// Closed List<Int32> element and mutation plans. Its source module must
// outlive the plan. Native callers handle null before entry.
// Receivers must remain alive for the call. Entry observers are read-only.
class LinkedListItem final {
public:
    LinkedListItem(const Module& core, const LinkedTarget& closed);
    LinkedListItem(const Module& core, const LinkedTarget& closed, Type predicate);
    bool predicate() const;
    const Method& target() const { return *body_.method; }
    const Method* exception_helper() const { return helper_; }
    const Function& exception_function() const { return functions_.at(Throw); }
    const Method* null_helper() const { return null_helper_; }
    bool message_only() const {
        return helper_ && helper_->name == "ThrowArgumentException" && helper_->parameter_count == 1;
    }
    const std::u16string& null_parameter() const { return null_parameter_; }
    bool append() const { return access_ == Access::AddRange; }
    bool search() const { return search_ != nullptr; }
    bool array_search() const { return search() && !signature().instance; }
    const LinkedListItem* failure(const Method* method) const;
    bool range() const { return append() || access_ == Access::InsertRange; }
    const Function& function() const { return body_; }
    const Signature& signature() const { return body_.signature; }
    bool writes() const { return access_ != Access::Read; }
    uint8_t element() const { return element_; }
    const Image& image() const { return *body_.origin; }

    size_t bytes() const;
    const std::u16string& parameter() const { return parameter_; }
    const std::u16string& message() const { return message_; }

    struct Trace {
        struct Event {
            const Method* caller;
            const Instruction* site;
            const Method* callee;
            const char* event;
        };
        // Five nonrecursive calls, two services, one throw.
        std::array<Event, 13> events{};
        // Nested collection and array calls can need additional observations.
        // Avoid growing every interpreter frame for this optional audit.
        std::vector<Event> extra;
        size_t used = 0;

        Event& at(size_t index) {
            if (index == events.size() + extra.size()) extra.emplace_back();
            return index < events.size() ? events[index] : extra.at(index - events.size());
        }
    };
    [[nodiscard]] interp::Result execute(const IntLists& lists, uint32_t receiver,
                                         int32_t index, const interp::Options& options = {},
                                         Trace* trace = nullptr) const;
    [[nodiscard]] interp::Result execute_value(const IntLists& lists, uint32_t receiver,
                                               int32_t index, uint64_t& out,
                                               const interp::Options& options = {},
                                               Trace* trace = nullptr) const;

    struct ArrayStores;
    static Kind array_kind(uint8_t element);
    static bool bitwise_element(uint8_t element);
    static bool search_element(uint8_t element);

    // Array and list indexers call the same static CoreLib helper. Run
    // that sealed chain at the supplied, already verified array call site.
    [[nodiscard]] interp::Result execute_bounds(const Method& caller, const Instruction& site,
                                                 const interp::Options& options, Trace* trace) const;

    [[nodiscard]] interp::Result execute_search(IntLists& lists, Storage& arrays, uint32_t receiver,
                                                uint64_t value, int32_t start, int32_t length,
                                                const interp::Options& options = {}, Trace* trace = nullptr,
                                                const LinkedListItem** fault = nullptr,
                                                const ArrayStores* stores = nullptr) const;
    [[nodiscard]] interp::Result execute_span_index_of(IntLists* lists, Storage* arrays, uint32_t receiver,
                                                       uint32_t offset, uint64_t value, int32_t length,
                                                       const interp::Options& options = {}, Trace* trace = nullptr) const;
    const Method* span_index_method() const;
    [[nodiscard]] interp::Result execute_raw_int_search(const std::vector<int32_t>& items, int32_t value,
                                                        int32_t start, int32_t length,
                                                        const interp::Options& options = {},
                                                        Trace* trace = nullptr, uint32_t depth = 1) const;

    // The delegate can reenter the typed caller, replace its list storage or
    // raise a managed exception. All participating frames share one budget.
    struct Predicate {
        uint64_t& remaining;
        std::function<int32_t(const Function&, const Instruction&, int32_t)> invoke;
        std::function<void(const Function*)> activation;
        std::function<void(Trace&)> flush;
        bool missing = false;
    };
    [[nodiscard]] interp::Result execute_predicate(IntLists& lists, uint32_t receiver,
                                                   int32_t start, int32_t length, Predicate& callback,
                                                   const interp::Options& options = {}, Trace* trace = nullptr) const;

    [[nodiscard]] interp::Result execute_write(IntLists& lists, uint32_t receiver, int32_t index, int32_t value,
                                               const interp::Options& options = {}, Trace* trace = nullptr) const;
    [[nodiscard]] interp::Result execute_write_value(IntLists& lists, uint32_t receiver, int32_t index, uint64_t value,
                                                     const interp::Options& options = {},
                                                     Trace* trace = nullptr) const;

    // A sealed local iterator runs on the typed caller. While it is active
    // its callbacks and the CoreLib frame share the caller's instruction fuel.
    struct Enumeration {
        enum Action { Open, Move, Current, Close };
        uint64_t& remaining;
        std::function<int32_t(Action, const Instruction&)> invoke;
        std::function<void(const LinkedListItem&, const interp::Result&)> raise;
        std::function<void(Trace&)> flush;
        bool active = false;
    };

    // Only the typed caller can resolve an invocation-local view or a
    // callback-free ICollection<int> query. Keep the original object identity
    // separate from its backing, including when the view wraps the receiver.
    struct Collection {
        Kind backing;
        uint32_t id;
        int32_t count = -1;
        std::function<std::vector<int32_t>()> snapshot{};
    };

    [[nodiscard]] interp::Result execute_range(IntLists& lists, uint32_t receiver, int32_t index,
                                               Kind source, uint32_t id, Storage& arrays,
                                               const interp::Options& options = {}, Trace* trace = nullptr,
                                               Enumeration* cursor = nullptr,
                                               const Collection* collection = nullptr) const;

private:
    friend struct ListCapacityBoundary;
    friend class LinkedByteMove;
    friend class LinkedValueArray;
    friend class LinkedTextMove;
    friend class LinkedQueue;
    friend class LinkedSortedList;
    friend struct sorted_list_detail::VariantPlan;
    LinkedListItem() = default;
    enum class Access { Read, Set, Clear, Remove, Insert, InsertRange, AddRange, Reverse };
    enum class Path { Runtime, Invalid, Shift, Tail };
    Access access_ = Access::Read;
    bool has_references_ = false;
    uint8_t element_ = 8;
    void bind_write(const Module& core);
    interp::Result write(IntLists* lists, uint32_t receiver, int32_t index, uint64_t value, Path path,
                         const interp::Options& options, Trace* trace,
                         uint32_t depth = 1, uint64_t steps = 0) const;
    const Method* query_ = nullptr;
    struct ArrayMove;
    std::shared_ptr<const ArrayMove> array_move_;
    const Method* copy_ = nullptr;
    uint32_t version_field_ = 0;
    uint32_t query_spec_ = 0;
    enum Body : uint8_t {
        Throw, Factory, Argument, Resource, Getter, NullThrow, NullArgument, Count, Lookup, Construct, NullCtor
    };
    struct Run;
    Function body_;
    std::array<Function, Count> functions_{};
    std::array<const Method*, 3> services_{};
    std::u16string parameter_, key_, message_;
    const char* reason_ = nullptr;
    const Method* helper_ = nullptr;
    uint32_t size_field_ = 0;
    uint32_t items_field_ = 0;
    const Method* null_helper_ = nullptr;
    std::u16string null_parameter_;
    const char* null_reason_ = nullptr;
    struct Search;
    std::shared_ptr<const Search> search_;
    struct Insertion;
    std::shared_ptr<const Insertion> insertion_;
};

// A fresh concrete List can be called directly. Treat the member name
// only as a request to bind. The selected graph and the caller's original
// operand must also support the encoding, even for a cached MemberRef.
inline bool direct_list_candidate(std::string_view name) {
    return name == "Contains" || name == "IndexOf" || name == "LastIndexOf" ||
           name == "FindIndex" || name == "FindLastIndex" || name == "Remove" ||
           name == "RemoveAt" || name == "RemoveAll" || name == "RemoveRange" || name == "Reverse";
}

inline bool direct_list_entry(const LinkedListItem& entry) {
    if (entry.range()) return true;
    if (!entry.signature().instance) return false;
    if (entry.target().name == "RemoveAt") return entry.writes() && !entry.search();
    return entry.search() && direct_list_candidate(entry.target().name);
}

}  // namespace novaclr::vm::typed

#endif
