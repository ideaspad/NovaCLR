#ifndef NOVACLR_THREADING_COORDINATOR_H
#define NOVACLR_THREADING_COORDINATOR_H

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <vector>

namespace novaclr::threading {

using Ticket = std::uint64_t;
using Roots = std::vector<std::uint64_t>;
enum class Access { Read, Write };
enum class Status { Ok, Invalid, Conflict, Closing, Timeout, CollectionFailed };
enum class State { Idle, Running, Waiting, Parked };

// Preserve the last abnormal exit after detach without retaining any roots.
struct ExitDiagnostic {
    std::size_t count = 0;
    Ticket ticket = 0;
    State state = State::Idle;
    std::size_t root_count = 0;
    bool unwinding = false;
};

// One coordinator per heap. The creating thread drives collection and shutdown.
// The VM must join workers before destruction. Tickets cannot migrate between
// threads. No attached thread can mutate another thread's execution state.
class Coordinator {
public:
    Coordinator();

    [[nodiscard]] Status attach(Ticket& out);
    [[nodiscard]] Status detach(Ticket ticket);
    [[nodiscard]] Status enter(Ticket ticket, Access access);
    [[nodiscard]] Status leave(Ticket ticket);
    [[nodiscard]] bool has_access(Ticket ticket, Access access) const;

    // Publish all live references across this invocation's frames. Do not
    // touch the heap between a successful yield and a successful resume.
    [[nodiscard]] Status yield(Ticket ticket, const Roots& roots);
    [[nodiscard]] Status resume(Ticket ticket);
    [[nodiscard]] Status safepoint(Ticket ticket, const Roots& roots);

    // The synchronous callback borrows the snapshot only until it returns.
    // A timeout limits the rendezvous, never interrupts an ongoing collection.
    [[nodiscard]] Status collect(std::chrono::milliseconds timeout,
                                 const std::function<bool(const Roots&)>& visit);
    // Conflict starts draining. Retry after workers leave and detach.
    [[nodiscard]] Status close();
    [[nodiscard]] ExitDiagnostic last_abnormal_exit() const;

private:
    friend class ScopedAttachment;
    void finish_attachment(Ticket ticket, bool unwinding);
    struct Record {
        std::uint64_t thread;
        State state = State::Idle;
        Access access = Access::Read;
        Roots roots{};
    };

    // All helpers below require mutex_. Waits release it; no GC or host
    // callback runs under this lock.
    Record* find_current(Ticket ticket);
    Status acquire(Ticket ticket, State expected, Access access);
    void end_pause();

    const std::uint64_t owner_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    std::map<Ticket, Record> records_;
    ExitDiagnostic exit_{};
    bool pausing_ = false;
    bool draining_ = false;
    bool closed_ = false;
};

// Place at the outer worker boundary, before all frames. An unfinished
// invocation on unwind is terminal and starts draining. Never transfer the
// guard to another thread. It owns the matching detach.
class ScopedAttachment {
public:
    explicit ScopedAttachment(Coordinator& group);
    ~ScopedAttachment();
    ScopedAttachment(const ScopedAttachment&) = delete;
    ScopedAttachment& operator=(const ScopedAttachment&) = delete;

    [[nodiscard]] Ticket ticket() const { return ticket_; }
    [[nodiscard]] Status status() const { return status_; }

private:
    Coordinator& group_;
    Ticket ticket_ = 0;
    const int exceptions_;
    const Status status_;
};

}  // namespace novaclr::threading

#endif
