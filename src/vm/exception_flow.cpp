#include "exception_flow.h"

#include "base/kernel.h"

namespace novaclr::vm {
namespace {

bool contains(std::uint32_t begin, std::uint32_t length, std::uint32_t offset) noexcept {
    return offset >= begin && offset - begin < length;
}

void check_frame(const ExceptionFrame& frame) {
    if (frame.frame_index == UINT32_MAX || frame.il_offset == unknown_offset ||
        (frame.clause_count != 0 && !frame.clauses)) {
        throw Failure{Error::BadArgument, "invalid exception frame"};
    }
}

}  // namespace

ExceptionFlow::ExceptionFlow(std::uint32_t max_records, std::uint32_t max_snapshot_frames,
                             CatchMatch matches, void* context)
    : max_records_(max_records), max_snapshot_frames_(max_snapshot_frames),
      matches_(matches), context_(context) {
    if (!matches || max_records == 0 || max_snapshot_frames == 0) {
        throw Failure{Error::BadArgument, "invalid exception flow configuration"};
    }
    records_.reserve(max_records);
    frames_.reserve(max_snapshot_frames);
}

void ExceptionFlow::check_entry(std::uint32_t count) const {
    if (!idle() && records_.back().phase != Phase::Filter && records_.back().phase != Phase::Cleanup) {
        throw Failure{Error::WrongState, "exception transition awaiting frame discard"};
    }
    if (records_.size() == max_records_ || count > max_snapshot_frames_ - frames_.size()) {
        throw Failure{Error::LimitExceeded, "exception flow capacity exhausted"};
    }
}

ExceptionAction ExceptionFlow::raise(std::uint64_t root, const ExceptionFrame* frames, std::uint32_t count,
                                      std::uint32_t first_frame, ExceptionOrigin origin) {
    if (!root || !frames || first_frame >= count) {
        throw Failure{Error::BadArgument, "missing exception root or frames"};
    }
    // A filter executes in the scope of an older frame. The original frames
    // stay alive, but no handler from that chain may catch the filter's error.
    std::uint32_t floor = 0;
    for (auto i = records_.rbegin(); i != records_.rend(); ++i) {
        if (i->phase == Phase::Filter) {
            floor = frames_[i->end - 1].frame_index + 1;
            break;
        }
    }
    const bool stop_at_filter = floor > first_frame;
    if (!stop_at_filter) {
        floor = first_frame;
    }
    if (count < floor || (!idle() && records_.back().phase == Phase::Cleanup &&
                          count <= frames_[records_.back().cursor - 1].frame_index)) {
        throw Failure{Error::WrongState, "missing suspended exception frame"};
    }
    if (count == floor) {
        return end_filter(false);
    }
    check_entry(count - floor);
    for (std::uint32_t i = floor; i < count; ++i) {
        check_frame(frames[i]);
        if (frames[i].frame_index != i) {
            throw Failure{Error::BadArgument, "unordered exception frames"};
        }
    }
    const auto begin = static_cast<std::uint32_t>(frames_.size());
    const auto end = begin + (count - floor);
    frames_.insert(frames_.end(), frames + floor, frames + count);
    records_.push_back(Record{root, begin, end, end});
    records_.back().stop_at_filter = stop_at_filter;
    records_.back().origin = origin;
    return advance();
}

ExceptionAction ExceptionFlow::leave(ExceptionFrame frame, std::uint32_t target) {
    check_frame(frame);
    if (target == unknown_offset) {
        throw Failure{Error::BadArgument, "invalid leave destination"};
    }
    check_entry(1);
    if (!idle()) {
        const auto& parent = records_.back();
        const auto active = frames_[parent.cursor - 1].frame_index;
        if ((parent.phase == Phase::Filter && frame.frame_index <= frames_[parent.end - 1].frame_index) ||
            (parent.phase == Phase::Cleanup && (frame.frame_index < active ||
             (frame.frame_index == active && !contains(parent.cleanup_offset, parent.cleanup_length, target))))) {
            throw Failure{Error::WrongState, "leave escapes an active filter or cleanup"};
        }
    }
    const auto begin = static_cast<std::uint32_t>(frames_.size());
    frames_.push_back(frame);
    records_.push_back(Record{0, begin, begin + 1, begin + 1});
    auto& record = records_.back();
    record.phase = Phase::Unwind;
    record.target_frame = frame.frame_index;
    record.target = target;
    return advance();
}

ExceptionAction ExceptionFlow::end_filter(bool accepted) {
    if (idle() || records_.back().phase != Phase::Filter) {
        throw Failure{Error::WrongState, "no pending filter"};
    }
    auto& record = records_.back();
    record.phase = Phase::Search;
    if (accepted) {
        const auto& frame = frames_[record.cursor - 1];
        record.target_frame = frame.frame_index;
        record.target = frame.clauses[record.next_clause - 1].handler_offset;
    }
    return advance();
}

ExceptionAction ExceptionFlow::end_cleanup() {
    if (idle() || records_.back().phase != Phase::Cleanup) {
        throw Failure{Error::WrongState, "no pending cleanup"};
    }
    records_.back().phase = Phase::Unwind;
    return advance();
}

ExceptionAction ExceptionFlow::popped() {
    if (idle() || records_.back().phase != Phase::Pop) {
        throw Failure{Error::WrongState, "no pending frame discard"};
    }
    auto& record = records_.back();
    // The VM has discarded the top physical frame. This record is already
    // unwinding, so its search can never revisit that frame. Ancestors still
    // own their separate snapshots below this record's begin.
    frames_.pop_back();
    --record.end;
    record.cursor = record.end;
    record.next_clause = 0;
    record.phase = Phase::Unwind;
    return advance();
}

void ExceptionFlow::abort() noexcept {
    records_.clear();
    frames_.clear();
}

void ExceptionFlow::finish() {
    frames_.resize(records_.back().begin);
    records_.pop_back();
}

void ExceptionFlow::cross_cleanups(std::uint32_t frame_index, std::uint32_t target) {
    // A nested throw can be caught inside the running finally. Its parent's
    // destination is obsolete only when the second pass really exits that region.
    const auto top = records_.size() - 1;
    auto first = top;
    while (first) {
        const auto& parent = records_[first - 1];
        if (parent.phase != Phase::Cleanup || frames_[parent.cursor - 1].frame_index != frame_index ||
            (target != unknown_offset && contains(parent.cleanup_offset, parent.cleanup_length, target))) {
            break;
        }
        --first;
    }
    if (first == top) {
        return;
    }

    // Reclaim superseded records now. A chain of replacements in successive
    // finally blocks must consume capacity only for live searches. Move the
    // current snapshot towards lower indices, preserving suspended ancestors.
    auto current = records_.back();
    const auto shift = current.begin - records_[first].begin;
    for (auto i = current.begin; i < current.end; ++i) {
        frames_[i - shift] = frames_[i];
    }
    current.begin -= shift;
    current.end -= shift;
    current.cursor -= shift;
    frames_.resize(current.end);
    records_.resize(first + 1);
    records_.back() = current;
}

ExceptionAction ExceptionFlow::advance() {
    // Each iteration consumes a clause, crosses a frame, changes pass or
    // removes a failed nested dispatch. No native recursion for nested filters.
    for (;;) {
        auto& record = records_.back();
        if (record.phase == Phase::Search &&
            (record.target_frame != UINT32_MAX || record.cursor == record.begin)) {
            record.phase = Phase::Unwind;
            record.cursor = record.end;
            record.next_clause = 0;
        }
        if (record.cursor == record.begin) {
            const auto root = record.root;
            const auto origin = record.origin;
            const bool stop_at_filter = record.stop_at_filter;
            finish();
            if (!stop_at_filter) {
                // At a class initializer boundary the VM owns wrapping and
                // publication. An outer search may still be suspended.
                return {ExceptionStep::Unhandled, UINT32_MAX, unknown_offset, root, origin};
            }
            // Only the nearest filter can stop an otherwise unhandled search.
            // Its saved clause cursor already points past the rejected filter.
            if (records_.empty() || records_.back().phase != Phase::Filter) {
                abort();
                throw Failure{Error::InternalError, "missing suspended filter record"};
            }
            records_.back().phase = Phase::Search;
            continue;
        }

        const auto& frame = frames_[record.cursor - 1];
        const auto index = frame.frame_index;
        if (record.next_clause < frame.clause_count) {
            const auto& clause = frame.clauses[record.next_clause++];
            if (!contains(clause.try_offset, clause.try_length, frame.il_offset)) {
                continue;
            }
            if (record.phase == Phase::Search) {
                if (clause.kind == ClauseKind::Filter) {
                    record.phase = Phase::Filter;
                    return {ExceptionStep::Filter, index, clause.class_token_or_filter_offset, record.root};
                }
                if (clause.kind == ClauseKind::Catch) {
                    try {
                        if (matches_(context_, index, clause.class_token_or_filter_offset, record.root)) {
                            record.target_frame = index;
                            record.target = clause.handler_offset;
                        }
                    } catch (...) {
                        // A VM failure must never look like a failed filter.
                        abort();
                        throw;
                    }
                }
                continue;
            }
            if (clause.kind != ClauseKind::Finally && !(clause.kind == ClauseKind::Fault && record.root)) {
                continue;
            }
            if (index == record.target_frame && contains(clause.try_offset, clause.try_length, record.target)) {
                continue;
            }
            record.phase = Phase::Cleanup;
            record.cleanup_offset = clause.handler_offset;
            record.cleanup_length = clause.handler_length;
            const ExceptionAction action{ExceptionStep::Cleanup, index, clause.handler_offset, record.root};
            cross_cleanups(index, action.il_offset);
            return action;
        }

        if (record.phase == Phase::Search) {
            --record.cursor;
            record.next_clause = 0;
            continue;
        }
        if (record.target_frame == index) {
            const ExceptionAction action{record.root ? ExceptionStep::Catch : ExceptionStep::Resume,
                                         index, record.target, record.root, record.origin};
            cross_cleanups(index, action.il_offset);
            finish();
            return action;
        }
        record.phase = Phase::Pop;
        const ExceptionAction action{ExceptionStep::Pop, index, unknown_offset, record.root};
        cross_cleanups(index, unknown_offset);
        return action;
    }
}

}  // namespace novaclr::vm
