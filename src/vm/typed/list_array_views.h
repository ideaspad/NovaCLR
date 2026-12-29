#ifndef NOVACLR_VM_TYPED_LIST_ARRAY_VIEWS_H
#define NOVACLR_VM_TYPED_LIST_ARRAY_VIEWS_H

#include <cstdint>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

// The invocation exclusively owns the list and its accounting. Span copies
// share one backing per array, without holding vector or element addresses.
class ListArrayViews final {
    struct Owner {
        uint32_t& allocated;
    };

public:
    struct Backing {
        std::weak_ptr<Owner> owner;
        std::vector<int32_t> retired;
        bool detached = false;

        ~Backing() {
            if (auto live = owner.lock()) live->allocated -= static_cast<uint32_t>(retired.size());
        }
    };

    std::shared_ptr<Backing> acquire(uint32_t& allocated) {
        if (auto backing = current_.lock()) return backing;
        if (!owner_) owner_ = std::make_shared<Owner>(Owner{allocated});
        auto backing = std::make_shared<Backing>();
        backing->owner = owner_;
        current_ = backing;
        return backing;
    }

    // A live span prevents reclaiming the previous capacity at replacement.
    static uint32_t credit(const ListArrayViews* views, uint32_t capacity) noexcept {
        return views && !views->current_.expired() ? 0u : capacity;
    }

    // Commit only once the new array is initialized and the field store
    // executes. Moving the old allocation cannot fail or duplicate its charge.
    static uint32_t replace(ListArrayViews* views, std::vector<int32_t>& data,
                            std::vector<int32_t>& next) noexcept {
        if (views) {
            if (auto backing = views->current_.lock()) {
                backing->retired.swap(data);
                backing->detached = true;
                views->current_.reset();
            }
        }
        data.swap(next);
        return static_cast<uint32_t>(next.size());
    }

private:
    std::shared_ptr<Owner> owner_;
    std::weak_ptr<Backing> current_;
};

}  // namespace novaclr::vm::typed

#endif
