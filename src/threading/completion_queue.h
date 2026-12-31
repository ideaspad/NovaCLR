#ifndef NOVACLR_THREADING_COMPLETION_QUEUE_H
#define NOVACLR_THREADING_COMPLETION_QUEUE_H

#include "base/kernel.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace novaclr::threading {

struct CompletionTicket {
    std::uint64_t context = 0;
    std::uint64_t serial = 0;
    std::uint32_t slot = 0;
};

// All identifiers name registrations held by the caller, never heap addresses.
// Zero denotes the default scheduler or an absent execution context.
struct Continuation {
    std::uint64_t request;
    std::uint64_t root;
    std::uint64_t target;
    std::uint64_t scheduler;
    std::uint64_t execution_context;
    std::uint64_t budget;
};

enum class CompletionAction { Resume, Release };
enum class PumpResult { Work, Pending, TimedOut, NeedSpace, Closed };

struct CompletionItem {
    CompletionTicket ticket;
    Continuation continuation;
    CompletionAction action;
    bool canceled;
    std::int64_t value;
};

struct CompletionReport {
    std::uint64_t context;
    bool faulted;
    std::uint64_t request;
    Error error;
    std::uint32_t il_offset;
};

struct CompletionProgress {
    std::uint32_t live;
    std::uint32_t producers;
    std::uint32_t ready;
    bool closing;
    bool faulted;
    bool closed;
};

// One queue per nonzero context generation. Its creating thread owns the pump
// and must outlive the queue. The caller keeps the queue and its registrations
// alive through Closed. Workers may only use value tickets and native results.
class CompletionQueue final {
public:
    using Deadline = std::chrono::steady_clock::time_point;

    class Visit final {
    public:
        Visit(const Visit&) = delete;
        Visit& operator=(const Visit&) = delete;
        ~Visit();
        explicit operator bool() const noexcept { return queue_ != nullptr; }
        bool complete(std::int64_t value);
        // Reports a terminal context failure, independent of delivery races.
        bool fault(Error error, std::uint32_t il_offset);

    private:
        friend class CompletionQueue;
        Visit(CompletionQueue* queue, CompletionTicket ticket) : queue_(queue), ticket_(ticket) {}
        CompletionQueue* queue_;
        CompletionTicket ticket_;
    };

    CompletionQueue(std::uint64_t context, std::uint32_t capacity);
    // Register before starting the producer. A successor must be installed
    // before finishing its running predecessor, including while closing.
    CompletionTicket submit(Continuation continuation, CompletionTicket parent = {});
    // Only an unpublished independent reservation, before giving the ticket
    // to an external producer, may be rolled back on failed VM admission.
    void withdraw_unpublished(CompletionTicket ticket);
    bool owner_fault(std::uint64_t request, Error error, std::uint32_t il_offset);
    CompletionReport report() const;
    Visit enter(CompletionTicket ticket);
    bool cancel(CompletionTicket ticket);
    // External confirmation that no new visit can start. Existing visits
    // retain the producer's registration until their destructors run.
    bool confirm_stopped(CompletionTicket ticket);
    void request_close();
    CompletionProgress progress() const;

    // Owner only. Advance claims at most one action. For Resume, obtain VM
    // execution permission, then call begin_resume before running any code.
    // A fault during this gap revokes the claim. Release requires GC cleanup
    // permission and is never a second delivery. Finish every claim, even a
    // revoked one, after its action has stopped using the borrowed data.
    PumpResult advance(Deadline deadline, CompletionItem& item,
                       CompletionReport* report = nullptr, std::size_t capacity_bytes = 0);
    bool begin_resume(CompletionTicket ticket);
    void finish(const CompletionItem& item);

private:
    enum class Phase { Free, Waiting, Ready, Claimed, Running, Finished, Releasing };
    struct Slot {
        CompletionItem item{};
        Phase phase = Phase::Free;
        std::uint32_t visits = 0;
        bool stopped = false;
        bool handed_off = false;
        bool independent = false;
        bool observed = false;
    };

    void check_owner() const;
    Slot* lookup(CompletionTicket ticket);
    void enqueue(Slot& slot, CompletionAction action);
    void try_release(Slot& slot);
    bool post(CompletionTicket ticket, bool canceled, std::int64_t value);
    bool record_fault(CompletionTicket ticket, Error error, std::uint32_t il_offset);
    bool set_fault(std::uint64_t request, Error error, std::uint32_t il_offset);
    void leave(CompletionTicket ticket);

    const std::thread::id owner_;
    mutable std::mutex mutex_;
    std::vector<Slot> slots_;
    std::vector<std::uint32_t> ready_;
    std::size_t head_ = 0;
    std::uint32_t count_ = 0;
    std::uint32_t live_ = 0;
    std::uint64_t serial_ = 0;
    CompletionReport report_;
    bool busy_ = false;
    bool closing_ = false;
    bool closed_ = false;
};

}  // namespace novaclr::threading

#endif
