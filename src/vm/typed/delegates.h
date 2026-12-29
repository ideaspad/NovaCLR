#ifndef NOVACLR_VM_TYPED_DELEGATES_H
#define NOVACLR_VM_TYPED_DELEGATES_H

#include "vm/typed/expression_program.h"

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::vm::typed {

struct Plan;

struct Listener {
    uint32_t object; // zero for open static or a null-bound first parameter
    uint32_t method; // Local or imported MethodDef key, or a checked closed interface MemberRef
    uint32_t program = 0; // mutually exclusive with a MethodDef binding
};

struct DelegateError {
    int32_t status;
    const char* reason;
};

// One instance per typed image heap. The owner validates binding and
// keeps targets alive. Published lists never change, even during reentry.
class Delegates {
public:
    // Only verified frame-local arrays use this storage. No handle may
    // escape its creating frame; the numeric ID can be reused on return.
    class LocalArrays {
    public:
        explicit LocalArrays(Delegates& owner) noexcept;
        LocalArrays(const LocalArrays&) = delete;
        LocalArrays& operator=(const LocalArrays&) = delete;
        ~LocalArrays();

    private:
        Delegates& owner_;
        uint32_t arrays_;
        uint32_t items_;
    };
    [[nodiscard]] LocalArrays local_arrays() noexcept { return LocalArrays(*this); }

    uint32_t create(uint32_t type, Listener listener, bool open = false);
    uint32_t bind_embedded(const Plan& plan, uint32_t type, Listener listener, bool open);
    // Requires the verified static MethodSpec. Raw create() still rejects
    // an unbound imported generic instance key.
    uint32_t open_generic_static(uint32_t type, uint32_t method);
    // Only the checked ldvirtftn path may publish a boxed interface slot.
    uint32_t close_boxed(uint32_t type, uint32_t object, uint32_t member);
    uint32_t compile(uint32_t type, ExpressionProgram program);
    const ExpressionProgram& program(uint32_t id) const;
    void rebind(uint32_t id, uint32_t replacement);
    uint32_t combine(uint32_t a, uint32_t b);
    uint32_t remove(uint32_t a, uint32_t b);
    uint32_t remove_all(uint32_t a, uint32_t b);
    uint32_t clone(uint32_t id);
    // Array IDs belong to the separate DelegateArray handle space.
    uint32_t invocation_list(uint32_t id);
    uint32_t new_array(int32_t length);
    int32_t array_length(uint32_t array_id) const;
    uint32_t element(uint32_t array_id, int32_t index) const;
    void set_element(uint32_t array_id, int32_t index, uint32_t id);
    uint32_t combine_array(uint32_t array_id);
    bool equal(uint32_t a, uint32_t b) const;
    int32_t hash_code(uint32_t id) const;
    uint32_t type(uint32_t id) const;
    uint32_t target(uint32_t id) const;
    bool has_single_target(uint32_t id) const;
    uint32_t invocation_count(uint32_t id) const;
    uint32_t invocation_at(uint32_t id, uint32_t index) const;
    Listener listener_at(uint32_t id, uint32_t index) const;
    std::vector<Listener> listeners(uint32_t id) const;

    // A weak observer names the delegate object, not its last receiver.
    // The lookup index is never a root. Only actual owners trace these IDs.
    uint32_t weak_identity(uint32_t id) const { return get(id).identity; }
    void observe(uint32_t id, uint32_t identity);
    uint32_t observed_delegate(uint32_t identity) const;

    template<class Alive>
    void sweep_identities(Alive alive) {
        for (auto it = observed_.begin(); it != observed_.end();) {
            if (alive(it->first)) {
                ++it;
            } else {
                entries_.at(it->second - 1).identity = 0;
                it = observed_.erase(it);
            }
        }
    }

    template<class Visit>
    void trace(uint32_t id, Visit visit) const {
        trace(id, visit, [](uint32_t) {});
    }

    template<class Visit, class RetainMethod>
    void trace(uint32_t id, Visit visit, RetainMethod retain_method) const {
        // An open singleton can itself be a shallow clone in a multicast list.
        // Resolve its original dispatch target even if observed after cloning.
        const auto identity = [&](uint32_t handle, const Entry& entry) {
            if (entry.identity) visit(entry.identity);
            if (entry.dispatch_owner && entry.dispatch_owner != handle) {
                const auto owner = get(entry.dispatch_owner).identity;
                if (owner) visit(owner);
            }
        };
        const auto& list = get(id);
        identity(id, list);
        for (const auto item : list.ids) {
            const auto& single = get(item);
            if (item != id) identity(item, single);
            if (single.target.object) visit(single.target.object);
            retain_method(single.target.method);
        }
    }

    void append_roots(std::vector<uint64_t>& roots, uint32_t id) const {
        trace(id, [&](uint32_t ref) { roots.push_back(ref); });
    }

private:
    struct Entry {
        uint32_t type;
        Listener target; // only for a singleton
        std::vector<uint32_t> ids; // original singletons, in invocation order
        uint32_t identity = 0;
        uint32_t dispatch_owner = 0; // original open delegate or multicast object shared by shallow clones
    };
    std::vector<Entry> entries_;
    std::vector<ExpressionProgram> programs_;
    uint32_t program_size_ = 0;
    uint32_t slots_ = 0;
    struct Array {
        uint32_t start;
        uint32_t count;
    };
    std::vector<Array> arrays_;
    std::vector<uint32_t> array_items_;
    std::map<uint32_t, uint32_t> observed_; // heap identity -> exact delegate

    const Entry& get(uint32_t id) const;
    const Array& array(uint32_t id) const;
    bool same_listener(uint32_t a, uint32_t b) const;
    void check_types(uint32_t a, uint32_t b) const;
    uint32_t subtract(uint32_t a, uint32_t b, bool all);
    // The private loader verifies an image-qualified MethodDef. Raw
    // listener tokens still go through create's ordinary shape checks.
    friend class PrivateImages;
    uint32_t publish_singleton(uint32_t type, Listener listener, bool open);
    uint32_t publish(Entry entry);
};

}  // namespace novaclr::vm::typed

#endif
