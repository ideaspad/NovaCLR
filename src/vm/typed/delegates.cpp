#include "vm/typed/delegates.h"
#include "vm/typed/delegate_type_key.h"
#include "vm/typed/instance_method_key.h"
#include "vm/typed/plan.h"

#include <algorithm>
#include <cstddef>
#include <new>
#include <utility>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t max_handles = 65536;
constexpr uint32_t max_list = 4096;
constexpr uint32_t max_slots = 262144;

[[noreturn]] void exhausted() {
    throw DelegateError{7, "delegate storage limit"};
}

bool bound_listener(Listener listener, bool open) {
    const auto kind = listener.method >> 24;
    // CreateDelegate may explicitly bind null to a nonvirtual instance
    // method. Its verified body faults only if it dereferences that target.
    const bool bound = kind == 6 || (listener.object && imported_listener(listener.method)) ||
                       (!open && projected_instance_method(listener.method)) ||
                       (kind == 0xe2 && ((listener.method >> 16) & 0xffu) && (listener.method & 0xffffu));
    return bound && (listener.method & 0xffffffu);
}

}  // namespace

const Delegates::Entry& Delegates::get(uint32_t id) const {
    if (!id) {
        throw DelegateError{6, "System.NullReferenceException"};
    }
    if (id > entries_.size()) {
        throw DelegateError{6, "invalid delegate handle"};
    }
    return entries_[id - 1];
}

void Delegates::observe(uint32_t id, uint32_t identity) try {
    const auto& entry = get(id);
    if (!identity || !entry.type || entry.identity || !observed_.emplace(identity, id).second)
        throw DelegateError{3, "invalid delegate identity"};
    entries_[id - 1].identity = identity;
} catch (const std::bad_alloc&) {
    exhausted();
}

uint32_t Delegates::observed_delegate(uint32_t identity) const {
    const auto found = observed_.find(identity);
    return found == observed_.end() ? 0 : found->second;
}

uint32_t Delegates::type(uint32_t id) const {
    return id ? get(id).type : 0;
}

uint32_t Delegates::target(uint32_t id) const {
    // MulticastDelegate.Target is the last receiver, including null for a
    // static tail. The original singletons remain alive for this invocation.
    const auto& listener = get(get(id).ids.back()).target;
    if (listener.program) throw DelegateError{5, "expression delegate target reflection"};
    return listener.object;
}

bool Delegates::has_single_target(uint32_t id) const {
    return get(id).ids.size() == 1;
}

uint32_t Delegates::invocation_count(uint32_t id) const {
    return static_cast<uint32_t>(get(id).ids.size());
}

uint32_t Delegates::invocation_at(uint32_t id, uint32_t index) const {
    const auto& ids = get(id).ids;
    if (index >= ids.size()) {
        throw DelegateError{6, "System.IndexOutOfRangeException"};
    }
    return ids[index];
}

Listener Delegates::listener_at(uint32_t id, uint32_t index) const {
    // An invocation may create more delegates. Do not expose an entry
    // reference that could be invalidated by a reentrant vector resize.
    return get(invocation_at(id, index)).target;
}

bool Delegates::same_listener(uint32_t a, uint32_t b) const {
    const auto lhs = get(a).target;
    const auto rhs = get(b).target;
    return lhs.object == rhs.object && lhs.method == rhs.method && lhs.program == rhs.program;
}

bool Delegates::equal(uint32_t a, uint32_t b) const {
    // Check handles before taking the identity shortcut. Unlike Combine,
    // comparisons across delegate types are legal and yield false.
    if (type(a) != type(b)) {
        return false;
    }
    if (a == b) {
        return true;
    }
    const auto& left = get(a).ids;
    const auto& right = get(b).ids;
    if (left.size() != right.size()) {
        return false;
    }
    for (size_t i = 0; i < left.size(); ++i) {
        if (!same_listener(left[i], right[i])) {
            return false;
        }
    }
    return true;
}

int32_t Delegates::hash_code(uint32_t id) const {
    // Hash the same identities used by equal(). Runtime-specific singleton
    // hashes are opaque; the multicast recurrence preserves list order.
    const auto& list = get(id);
    uint32_t hash = 0;
    for (const auto item : list.ids) {
        const auto target = get(item).target;
        uint32_t part = list.type;
        part = (part ^ target.object) * 16777619u;
        part = (part ^ target.method) * 16777619u;
        if (target.program) part = (part ^ target.program) * 16777619u;
        hash = hash * 33u + part;
    }
    return hash <= INT32_MAX ? static_cast<int32_t>(hash) : -1 - static_cast<int32_t>(~hash);
}

void Delegates::check_types(uint32_t a, uint32_t b) const {
    const auto left = type(a);
    const auto right = type(b);
    if (left && right && left != right) {
        throw DelegateError{6, "System.ArgumentException"};
    }
}

uint32_t Delegates::publish(Entry entry) {
    const auto count = static_cast<uint32_t>(entry.ids.size());
    if (entries_.size() >= max_handles || count > max_slots - slots_) {
        exhausted();
    }
    // A multicast clone shares the original singleton IDs but is itself a
    // distinct object, even if the source already has a weak observer.
    entry.identity = 0;
    entries_.push_back(std::move(entry));
    slots_ += count;
    return static_cast<uint32_t>(entries_.size());
}

uint32_t Delegates::compile(uint32_t type, ExpressionProgram program) try {
    const auto cost = 1u + program.code.size();
    if (cost > (1u << 20) - program_size_) exhausted();
    programs_.push_back(std::move(program));
    program_size_ += static_cast<uint32_t>(cost);
    // A query provider's callback stays internal. It has no CLR delegate
    // TypeSpec when Func appears only inside a quoted lambda.
    if (!type) {
        const auto id = static_cast<uint32_t>(entries_.size()) + 1;
        return publish({0, {0, 0, static_cast<uint32_t>(programs_.size())}, {id}});
    }
    return create(type, {0, 0, static_cast<uint32_t>(programs_.size())});
} catch (const std::bad_alloc&) {
    exhausted();
}

const ExpressionProgram& Delegates::program(uint32_t id) const {
    if (!id || id > programs_.size()) throw DelegateError{3, "invalid expression program"};
    return programs_[id - 1];
}

uint32_t Delegates::bind_embedded(const Plan& plan, uint32_t token, Listener listener, bool open) {
    // Raw create() accepts only real metadata types. A private type key
    // also requires a verified signature and listener in the current plan.
    const auto target = plan.methods.find(listener.method);
    if (!embedded_delegate(token) || !plan.delegate_signatures.count(token) ||
        target == plan.methods.end() || listener.program || (open && listener.object))
        throw DelegateError{3, "invalid embedded delegate binding"};
    const bool generic_static = open && !target->second.signature.instance && imported_closed_method(listener.method);
    if (!generic_static && !bound_listener(listener, open))
        throw DelegateError{6, "invalid delegate binding token"};
    return publish_singleton(token, listener, open);
}

uint32_t Delegates::open_generic_static(uint32_t token, uint32_t method) try {
    const auto table = token >> 24;
    if ((table != 1 && table != 2 && table != 0x1b) || !(token & 0xffffffu) || !imported_closed_method(method))
        throw DelegateError{3, "invalid static generic delegate token"};
    return publish_singleton(token, {0, method}, true);
} catch (const std::bad_alloc&) {
    exhausted();
}

uint32_t Delegates::close_boxed(uint32_t token, uint32_t object, uint32_t member) {
    const auto table = token >> 24;
    if ((table != 2 && table != 0x1b) || !(token & 0xffffffu) || !object ||
        member >> 24 != 10 || !(member & 0xffffffu))
        throw DelegateError{3, "invalid closed boxed delegate token"};
    return publish_singleton(token, {object, member}, false);
}

uint32_t Delegates::create(uint32_t token, Listener listener, bool open) try {
    const auto table = token >> 24;
    const bool valid = listener.program
        ? table == 0x1b && !listener.object && !listener.method && listener.program <= programs_.size()
        : bound_listener(listener, open);
    if ((table != 1 && table != 2 && table != 0x1b) || !(token & 0xffffffu) ||
        !valid || (open && (listener.object || listener.program))) {
        throw DelegateError{6, "invalid delegate binding token"};
    }
    return publish_singleton(token, listener, open);
} catch (const std::bad_alloc&) {
    exhausted();
}

uint32_t Delegates::publish_singleton(uint32_t token, Listener listener, bool open) try {
    const auto id = static_cast<uint32_t>(entries_.size()) + 1;
    return publish({token, listener, {id}, 0, open ? id : 0});
} catch (const std::bad_alloc&) {
    exhausted();
}

void Delegates::rebind(uint32_t id, uint32_t replacement) {
    const auto& original = get(id);
    const auto& source = get(replacement);
    if (original.type != source.type || original.ids.size() != 1 || source.ids.size() != 1) {
        throw DelegateError{5, "unsupported multicast constructor receiver"};
    }
    // Calling a base constructor replaces the binding on this delegate
    // identity. Existing invocation lists and clones keep their own IDs.
    entries_[id - 1].target = source.target;
    entries_[id - 1].dispatch_owner = source.dispatch_owner ? id : 0;
}

uint32_t Delegates::clone(uint32_t id) try {
    auto copy = get(id);
    if (copy.ids.size() == 1) {
        // The invocation list names the clone, but an open binding still
        // dispatches through the original. A closed clone keeps its receiver.
        copy.ids.front() = static_cast<uint32_t>(entries_.size()) + 1;
    } else if (!copy.dispatch_owner) {
        // Repeated shallow clones retain only the initial multicast owner.
        copy.dispatch_owner = id;
    }
    return publish(std::move(copy));
} catch (const std::bad_alloc&) {
    exhausted();
}

Delegates::LocalArrays::LocalArrays(Delegates& owner) noexcept
    : owner_(owner), arrays_(static_cast<uint32_t>(owner.arrays_.size())),
      items_(static_cast<uint32_t>(owner.array_items_.size())) {}

Delegates::LocalArrays::~LocalArrays() {
    owner_.arrays_.resize(arrays_);
    owner_.array_items_.resize(items_);
}

uint32_t Delegates::new_array(int32_t length) {
    if (length < 0) {
        throw DelegateError{6, "System.OverflowException"};
    }
    const auto count = static_cast<uint32_t>(length);
    const auto start = static_cast<uint32_t>(array_items_.size());
    if (count > max_list || count > max_slots - start || arrays_.size() >= max_handles) {
        exhausted();
    }
    try {
        array_items_.resize(start + count, 0);
        arrays_.push_back({start, count});
    } catch (const std::bad_alloc&) {
        array_items_.resize(start);
        exhausted();
    }
    return static_cast<uint32_t>(arrays_.size());
}

uint32_t Delegates::invocation_list(uint32_t id) {
    const auto& source = get(id).ids;
    const auto result = new_array(static_cast<int32_t>(source.size()));
    std::copy(source.begin(), source.end(), array_items_.begin() + arrays_.back().start);
    return result;
}

const Delegates::Array& Delegates::array(uint32_t id) const {
    if (!id) {
        throw DelegateError{6, "System.NullReferenceException"};
    }
    if (id > arrays_.size()) {
        throw DelegateError{6, "invalid delegate array handle"};
    }
    return arrays_[id - 1];
}

int32_t Delegates::array_length(uint32_t array_id) const {
    return static_cast<int32_t>(array(array_id).count);
}

uint32_t Delegates::element(uint32_t array_id, int32_t index) const {
    const auto& items = array(array_id);
    if (static_cast<uint32_t>(index) >= items.count) {
        throw DelegateError{6, "System.IndexOutOfRangeException"};
    }
    return array_items_[items.start + static_cast<uint32_t>(index)];
}

void Delegates::set_element(uint32_t array_id, int32_t index, uint32_t id) {
    // Check both handles and the index before mutating the snapshot.
    (void)element(array_id, index);
    if (id) {
        (void)get(id);
    }
    array_items_[arrays_[array_id - 1].start + static_cast<uint32_t>(index)] = id;
}

uint32_t Delegates::combine_array(uint32_t array_id) try {
    if (!array_id) {
        return 0;
    }
    const auto& items = array(array_id);
    uint32_t first = 0;
    size_t count = 0;
    for (uint32_t i = 0; i < items.count; ++i) {
        const auto id = array_items_[items.start + i];
        if (!id) {
            continue;
        }
        if (!first) {
            first = id;
        } else {
            check_types(first, id);
        }
        count += get(id).ids.size();
        if (count > max_list) {
            exhausted();
        }
    }
    if (!first || count == get(first).ids.size()) {
        return first;
    }
    Entry result{get(first).type, {}, {}};
    result.ids.reserve(count);
    for (uint32_t i = 0; i < items.count; ++i) {
        const auto id = array_items_[items.start + i];
        if (id) {
            const auto& source = get(id).ids;
            result.ids.insert(result.ids.end(), source.begin(), source.end());
        }
    }
    return publish(std::move(result));
} catch (const std::bad_alloc&) {
    exhausted();
}

uint32_t Delegates::combine(uint32_t a, uint32_t b) try {
    check_types(a, b);
    if (!a || !b) {
        return a ? a : b;
    }
    const auto& left = get(a);
    const auto& right = get(b);
    const auto size = left.ids.size() + right.ids.size();
    if (size > max_list) {
        exhausted();
    }
    Entry result{left.type, {}, {}};
    result.ids.reserve(size);
    result.ids.insert(result.ids.end(), left.ids.begin(), left.ids.end());
    result.ids.insert(result.ids.end(), right.ids.begin(), right.ids.end());
    return publish(std::move(result));
} catch (const std::bad_alloc&) {
    exhausted();
}

uint32_t Delegates::remove(uint32_t a, uint32_t b) {
    return subtract(a, b, false);
}

uint32_t Delegates::remove_all(uint32_t a, uint32_t b) {
    return subtract(a, b, true);
}

uint32_t Delegates::subtract(uint32_t a, uint32_t b, bool all) try {
    check_types(a, b);
    if (!a || !b) {
        return a;
    }
    const auto& source = get(a);
    const auto& ids = source.ids;
    const auto& pattern = get(b).ids;
    if (pattern.size() > ids.size()) {
        return a;
    }
    // Scan right to left so each complete match is the last occurrence
    // remaining in the list. Prefix lengths refer to the reversed pattern.
    const auto reversed = [&](size_t index) {
        return pattern[pattern.size() - 1 - index];
    };
    std::vector<size_t> prefix(pattern.size());
    const auto advance = [&](size_t matched, uint32_t id) {
        while (matched && !same_listener(reversed(matched), id)) {
            matched = prefix[matched - 1];
        }
        return same_listener(reversed(matched), id) ? matched + 1 : matched;
    };
    for (size_t i = 1; i < pattern.size(); ++i) {
        prefix[i] = advance(prefix[i - 1], reversed(i));
    }
    struct Survivor {
        uint32_t id;
        size_t matched;
    };
    std::vector<Survivor> kept;
    if (all) {
        kept.reserve(ids.size());
    }
    size_t start = ids.size();
    size_t matched = 0;
    for (size_t i = ids.size(); i > 0; --i) {
        const auto id = ids[i - 1];
        matched = advance(matched, id);
        if (all) {
            kept.push_back({id, matched});
        }
        if (matched != pattern.size()) {
            continue;
        }
        start = i - 1;
        if (!all) {
            break;
        }
        // Restore the surviving suffix's match state. A subsequent match
        // may straddle the gap, e.g. removing AB twice from AABB.
        kept.resize(kept.size() - pattern.size());
        matched = kept.empty() ? 0 : kept.back().matched;
    }
    if (start == ids.size()) {
        return a;
    }
    const auto remaining = all ? kept.size() : ids.size() - pattern.size();
    if (remaining == 0) {
        return 0;
    }
    if (remaining == 1) {
        return all ? kept.front().id : (start == 0 ? ids.back() : ids.front());
    }
    Entry result{source.type, {}, {}};
    result.ids.reserve(remaining);
    if (all) {
        for (auto it = kept.rbegin(); it != kept.rend(); ++it) {
            result.ids.push_back(it->id);
        }
    } else {
        result.ids.insert(result.ids.end(), ids.begin(), ids.begin() + start);
        result.ids.insert(result.ids.end(), ids.begin() + start + pattern.size(), ids.end());
    }
    return publish(std::move(result));
} catch (const std::bad_alloc&) {
    exhausted();
}

std::vector<Listener> Delegates::listeners(uint32_t id) const try {
    const auto& ids = get(id).ids;
    std::vector<Listener> result;
    result.reserve(ids.size());
    for (const auto item : ids) {
        result.push_back(get(item).target);
    }
    return result;
} catch (const std::bad_alloc&) {
    exhausted();
}

}  // namespace novaclr::vm::typed
