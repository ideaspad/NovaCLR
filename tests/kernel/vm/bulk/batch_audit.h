#ifndef NOVACLR_TESTS_KERNEL_VM_BULK_BATCH_AUDIT_H
#define NOVACLR_TESTS_KERNEL_VM_BULK_BATCH_AUDIT_H

#include "bcl/net10/service_catalog.h"
#include "gc/precise_heap.h"
#include "vm/managed_values.h"

#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace transit {

class BatchAudit {
    using Index = std::uint32_t;
    using Ref = novaclr::gc::ObjectRef;
    using Service = novaclr::bcl::net10::Service;
    static constexpr Index total = 4104;
    static constexpr Index batch_words = 2048;

    struct Word {
        Ref ref{};
        std::uint64_t bits = 0;
    };

public:
    BatchAudit(novaclr::gc::PreciseHeap& raw, const std::string& name, bool stress)
        : raw_(raw), stress_(stress), pure_(name == "PureLeft" || name == "PureRight"),
          right_(name == "Right" || name == "SplitRight" || name == "PureRight"),
          stride_(name == "Left" || name == "Right" ? 2 :
                  name == "SplitLeft" || name == "SplitRight" || pure_ ? 3 : 0) {}

    Index polls() const noexcept { return polls_; }
    Index checked_collections() const noexcept { return checked_; }
    bool active() const noexcept { return stride_ != 0; }

    void before(Service service, const novaclr::vm::ManagedValues& values, Index source) {
        if (!active()) return;
        require(!pending_, "Stress collection missing at a poll");
        if (service == Service::MoveReferences || service == Service::MoveBytes) {
            require((service == Service::MoveBytes) == pure_, "Wrong move variant");
            move(values, source);
        } else if (service == Service::PollGc) {
            require(!pure_ && ++polls_ == batches_, "Unexpected poll order");
            compare_snapshot();
            pending_ = stress_;
        } else if (service == Service::Collect) {
            require(copied_ == total - stride_, "Collection before the final copy");
            compare_snapshot();
        }
    }

    void collected(const novaclr::gc::CollectionStats& stats) {
        if (pure_) require(!stats.references_scanned, "Numeric array reported references");
        if (!pending_) return;
        pending_ = false;
        require(stats.references_scanned >= 2 * (total / stride_), "Did not scan the whole array");
        compare_snapshot();
        ++checked_;
    }

    void finish() const {
        if (!active()) return;
        require(copied_ == total - stride_ && batches_ == (pure_ ? 1u : 3u), "Wrong move total");
        require(!pending_ && polls_ == (pure_ ? 0u : 3u) && checked_ == (stress_ ? polls_ : 0u),
                "Missing collection between reference batches");
    }

private:
    static void require(bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    }

    Word word(Index i) const {
        const auto offset = 8 + i * 8;
        // In the mixed layout the scalar precedes the nested Links pair.
        const bool reference = !pure_ && (stride_ == 2 || i % stride_ != 0);
        require(raw_.reference_slot(owner_, offset) == reference, "Unexpected embedded reference map");
        Word result;
        if (reference) {
            result.ref = raw_.read_reference(owner_, offset);
        } else {
            const auto bytes = raw_.data(owner_);
            require(offset + sizeof(result.bits) <= bytes.size, "Numeric field outside the array");
            std::memcpy(&result.bits, bytes.data + offset, sizeof(result.bits));
        }
        return result;
    }

    void move(const novaclr::vm::ManagedValues& values, Index source) {
        const auto destination = values.address(source);
        const auto input = values.address(source + 1);
        const auto size = values.load_bits(source + 2);
        if (original_.empty()) {
            owner_ = input.owner();
            require(raw_.length(owner_) * stride_ == total && raw_.layout(owner_).size_bytes() == stride_ * 8,
                    "Wrong move layout");
            for (Index i = 0; i < total; ++i) original_.push_back(word(i));
        }
        const auto distance = right_ ? input.byte_offset(destination) : destination.byte_offset(input);
        const auto left = total - stride_ - copied_;
        const auto expected = pure_ || left < batch_words ? left : batch_words;
        require(left && batches_ == polls_ && owner_ == input.owner() && owner_ == destination.owner() &&
                distance == stride_ * 8 && size == expected * 8, "Wrong move order or length");
        ++batches_;
        copied_ += expected;
    }

    // Only the original words contribute to the expected result. Inspect
    // every slot, including untouched source words and partial elements,
    // both before and after each stress collection. No test roots are added.
    void compare_snapshot() const {
        require(raw_.alive(owner_) && original_.size() == total, "Move owner disappeared");
        for (Index i = 0; i < total; ++i) {
            Index from = i;
            if (right_ && i >= total - copied_) from -= stride_;
            if (!right_ && i < copied_) from += stride_;
            const auto expected = original_[from];
            const auto actual = word(i);
            require(actual.ref == expected.ref && actual.bits == expected.bits, "Wrong overlap snapshot");
        }
    }

    novaclr::gc::PreciseHeap& raw_;
    bool stress_, pure_, right_, pending_ = false;
    Index stride_, copied_ = 0, polls_ = 0, batches_ = 0, checked_ = 0;
    Ref owner_{};
    std::vector<Word> original_;
};

}  // namespace transit

#endif
