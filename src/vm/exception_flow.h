#ifndef NOVACLR_VM_EXCEPTION_FLOW_H
#define NOVACLR_VM_EXCEPTION_FLOW_H

#include <cstdint>
#include <vector>

namespace novaclr::vm {

enum class ClauseKind : std::uint32_t { Catch = 0, Filter = 1, Finally = 2, Fault = 4 };

// Prepared clauses in CLI order (inner regions first). The verifier owns IL
// boundaries, nesting, valid transfers and resolution of typed catch clauses.
struct ExceptionClause {
    ClauseKind kind;
    std::uint32_t try_offset;
    std::uint32_t try_length;
    std::uint32_t handler_offset;
    std::uint32_t handler_length;
    std::uint32_t class_token_or_filter_offset;
};

// A suspended caller reports its call instruction, never its return address.
// Clause tables are immutable and leased until the corresponding frame exits.
struct ExceptionFrame {
    std::uint32_t frame_index;
    std::uint32_t il_offset;
    const ExceptionClause* clauses;
    std::uint32_t clause_count;
};

enum class ExceptionStep { Filter, Cleanup, Catch, Resume, Pop, Unhandled };

// Original throw site remains stable across filters, cleanup and rethrow.
struct ExceptionOrigin {
    std::uint32_t token = 0;
    std::uint32_t method = 0;
    std::uint32_t il_offset = UINT32_MAX;
};

struct ExceptionAction {
    ExceptionStep step;
    std::uint32_t frame_index;  // UINT32_MAX at an unhandled exit
    std::uint32_t il_offset;    // UINT32_MAX for Pop or Unhandled
    std::uint64_t root;         // opaque live root ID, zero for normal leave
    ExceptionOrigin origin{};   // provided at Catch and Unhandled
};

// Match is a non-reentrant query against type facts, with no managed code
// or managed allocation. A failing query aborts dispatch before any transfer.
using CatchMatch = bool (*)(void* context, std::uint32_t frame_index, std::uint32_t class_token,
                            std::uint64_t root);

// One owner. Preallocate both limits before executing managed code. The caller
// publishes Catch/Unhandled roots before the next stop, and owns catch/rethrow
// history thereafter. No callback into managed code occurs during a transition.
class ExceptionFlow {
public:
    ExceptionFlow(std::uint32_t max_records, std::uint32_t max_snapshot_frames,
                  CatchMatch matches, void* context);
    ExceptionFlow(const ExceptionFlow&) = delete;
    ExceptionFlow& operator=(const ExceptionFlow&) = delete;

    // Pass the complete physical chain, outermost first.
    // first_frame bounds an initializer dispatch. During a filter, the
    // original chain is suspended. Push helper frames *above* that chain.
    ExceptionAction raise(std::uint64_t root, const ExceptionFrame* frames, std::uint32_t count,
                          std::uint32_t first_frame = 0, ExceptionOrigin origin = {});
    ExceptionAction leave(ExceptionFrame frame, std::uint32_t target);
    ExceptionAction end_filter(bool accepted);
    ExceptionAction end_cleanup();
    ExceptionAction popped();  // acknowledge exactly one Pop after discarding its frame
    void abort() noexcept;
    bool idle() const noexcept { return records_.empty(); }

    template<class Visit>
    void visit_roots(Visit&& visit) const {
        for (const auto& record : records_) {
            if (record.root != 0) {
                visit(record.root);
            }
        }
    }

private:
    enum class Phase { Search, Filter, Unwind, Cleanup, Pop };
    struct Record {
        std::uint64_t root;
        std::uint32_t begin;  // snapshot range in frames_, outermost first
        std::uint32_t end;
        std::uint32_t cursor;
        std::uint32_t next_clause = 0;
        std::uint32_t target_frame = UINT32_MAX;
        std::uint32_t target = UINT32_MAX;
        std::uint32_t cleanup_offset = 0;
        std::uint32_t cleanup_length = 0;
        Phase phase = Phase::Search;
        bool stop_at_filter = false;
        ExceptionOrigin origin{};
    };

    void check_entry(std::uint32_t count) const;
    void finish();
    void cross_cleanups(std::uint32_t frame_index, std::uint32_t target);
    ExceptionAction advance();
    std::vector<Record> records_;
    std::vector<ExceptionFrame> frames_;
    std::uint32_t max_records_;
    std::uint32_t max_snapshot_frames_;
    CatchMatch matches_;
    void* context_;
};

}  // namespace novaclr::vm

#endif
