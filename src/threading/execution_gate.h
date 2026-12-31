#ifndef NOVACLR_THREADING_EXECUTION_GATE_H
#define NOVACLR_THREADING_EXECUTION_GATE_H

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

namespace novaclr::threading {

// A gate uses a single root-record type agreed by its VM and collector.
// The publisher keeps the entire span immutable until execution resumes.
struct RootBatch {
    const void* data = nullptr;
    std::size_t count = 0;
};

struct Lease {
    std::uint64_t context = 0;
    std::uint64_t serial = 0;
    std::uint32_t slot = 0;
};

enum class ReturnMode { Continue, Cleanup };
enum class PollResult { Continue, Cleanup, StaleEpoch };
enum class PausePhase { Idle, Gathering, Scanning };

struct GateProgress {
    PausePhase phase = PausePhase::Idle;
    std::uint64_t epoch = 0;
    std::uint32_t executing = 0;
    std::uint32_t blocked = 0;
    std::uint32_t parked = 0;
    bool closing = false;
    bool faulted = false;
    bool closed = false;
};

// Internal to one context generation. The host authenticates the caller,
// scheduler and operation before using a ticket. It must retain the gate
// until all callers, including rejected entrants, have left the runtime.
class ExecutionGate {
public:
    ExecutionGate(std::uint64_t context, std::uint32_t capacity);

    std::uint64_t context() const noexcept { return context_; }
    bool try_enter(Lease& out);
    bool enter_when_idle(Lease& out);
    bool try_reserve(RootBatch roots, Lease& out);

    // A block replaces the execution ticket. Each return consumes the new
    // ticket once. External completion/quieting must precede cleanup.
    Lease block(Lease current, RootBatch roots);
    bool try_resume(Lease blocked, ReturnMode mode);
    bool resume_when_idle(Lease blocked, ReturnMode mode);
    void leave(Lease current);

    // Call at loop backedges and before retrying an uncommitted access.
    // A stale notification grants no rights. Re-poll without the hint.
    PollResult poll(Lease current, RootBatch roots, std::uint64_t expected_epoch = 0);

    // The initiating thread must first publish any roots via block().
    // The scan runs synchronously outside the admission mutex. Only the
    // gathering stage can time out. Batches are valid only during scan.
    using Scan = void (*)(const RootBatch* batches, std::size_t batch_count, void* state);
    bool pause_for(std::chrono::milliseconds timeout, Scan scan, void* state);
    // An explicit GC.Collect on the single VM owner. Publish the caller
    // under the same lock as external stops, without an admission gap.
    void scan_owned(Lease current, RootBatch roots, Scan scan, void* state);

    void request_close();
    void fault();
    // The runtime owns final teardown and may retire its handle only after
    // this one-shot seal succeeds and all external cleanup is complete.
    bool try_finish_close();
    GateProgress progress() const;

    // One non-blocking attempt per scope. On success perform only bounded
    // reads, writes and preallocated barriers. No allocation, parking, gate
    // calls or user code until this scope ends. Collector overload is usable
    // only on the scanning thread during the synchronous scan.
    class Access {
    public:
        Access(ExecutionGate& gate, Lease current);
        explicit Access(ExecutionGate& gate);
        ~Access();
        Access(const Access&) = delete;
        Access& operator=(const Access&) = delete;
        explicit operator bool() const noexcept { return lock_.owns_lock(); }

    private:
        std::unique_lock<std::mutex> lock_;
    };

private:
    enum class State { Free, Executing, Blocked, Parked };
    struct Slot {
        std::uint64_t serial = 0;
        std::thread::id owner;
        State state = State::Free;
        bool cleanup = false;
    };

    // All except access_ protected by admission_. Storage is preallocated.
    bool admit(RootBatch roots, bool execute, Lease& out);
    bool has_execution() const;
    bool matches(Lease ticket, State state) const;
    Slot& executing(Lease ticket);
    std::uint64_t issue_serial();
    void end_pause();
    void park(Lease current, RootBatch roots);
    void unpark(Lease current);

    const std::uint64_t context_;
    std::vector<Slot> slots_;
    std::vector<RootBatch> roots_;
    std::uint64_t last_serial_ = 0;
    GateProgress status_;
    std::thread::id scanner_;
    mutable std::mutex admission_;
    std::condition_variable changed_;
    std::mutex access_;
};

}  // namespace novaclr::threading

#endif
