#ifndef NOVACLR_VM_TYPED_TASK_VALUE_H
#define NOVACLR_VM_TYPED_TASK_VALUE_H

#include "vm/typed/async_bind.h"

#include <array>
#include <vector>

namespace novaclr::vm::typed {

enum class TaskOp : uint32_t {
    Completed, FromResult, FromException, WhenAny, WhenAll, Result, GetAwaiter, GetResult,
    IsCompleted, IsFaulted, IsCanceled, IsCompletedSuccessfully, Status, Wait,
    Error, ValueCtor, Continue, WhenAllSpan, WhenAnyArray, WhenAnySpan,
    WhenAllVoid, WhenAllVoidSpan, AsTask, Preserve, Equals, NotEquals,
    ValueFromResult, ValueFromException, ValueFromCanceled, ValueCompleted,
    WaitAll, WaitAny, WaitAsync, Delay, Dispose, Start, RunSynchronously, State, CreationOptions,
    Unwrap, CancelAfter, CancelAsync, Id,
    Service, FactoryCtor, FactoryToken, FactoryCreation, FactoryContinuation, FactoryScheduler,
    SchedulerLimit, SchedulerId, SchedulerContext,
    WorkCtor, StartNew, Run, CurrentId, ContinueAny, ContinueAll,
    RunAsync, BeginAsync, EndAsync, ApmComplete, ApmSynchronous,
    WhenEach, EachOpen, EachMove, EachCurrent, EachDispose, Observe,
    AdapterBegin, AdapterEnd, AdapterUnwrap,
    SchedulerCurrent, PairCtor, PairConcurrent, PairExclusive, PairComplete, PairCompletion,
    EventCtor, EventException, EventObserved, EventObserve, ObserveUnsafe
};

inline bool deferred_task_field(Type type) {
    return (type.kind == Kind::TaskSource || type.kind == Kind::TaskValue || type.kind == Kind::ValueTaskInt) &&
           async_scalar(type);
}

bool bind_task_value(const BindingRequest& request, Call& result);
bool task_each_dispose(const Module& module, const Call& call, Type actual);

// Invocation-local task identities. A completion source and its Task<int>
// share an index but retain distinct kinds. The fault holds the original
// exception identity for await, or the cancellation cause when available.
class TaskValues final {
public:
    struct Record {
        uint32_t value;
        uint32_t fault;
        bool array_result = false;
        bool pending = false;
        bool canceled = false;
        uint32_t cancellation = 0;
        bool nested_result = false;
        bool iterator_source = false;
        uint32_t result_high = 0; // upper word of a successful Int64 or Double
    };
    // Service handles 1..4 denote the system clock, default scheduler,
    // Task.Factory and Task<int>.Factory. Explicit factories start at 5.
    struct Factory {
        uint32_t token = 0, creation = 0, continuation = 0, scheduler = 0;
    };
    uint32_t create_factory(Factory value);
    Factory factory(uint32_t id) const;
    uint32_t completed();
    int32_t identity(uint32_t task_id);
    // Winners and exception identities must already refer to the compact graph.
    uint32_t retain_task(TaskValues& destination, uint32_t id, uint32_t winner,
                         const std::vector<uint32_t>& causes) const;
    // All input identities must already belong to the compact graph.
    uint32_t retain_join(TaskValues& destination, uint32_t id,
                         const std::map<uint32_t, uint32_t>& identities) const;
    uint32_t from_result(uint32_t value);
    uint32_t from_boolean(uint32_t value);
    uint32_t from_scalar(const AsyncScalar& family, uint32_t low, uint32_t high);
    uint32_t create(uint32_t value, uint32_t fault, uint32_t high = 0);
    uint32_t pending(bool iterator_source = false);
    bool complete(uint32_t id, uint32_t value, uint32_t fault, bool canceled = false,
                  uint32_t cancellation = 0, uint32_t high = 0);
    bool transfer(uint32_t id, uint32_t parent, bool copy_result);
    bool fail(uint32_t id, const std::vector<uint32_t>& causes);
    const Record& get(uint32_t id) const;
    uint32_t new_array(int32_t length);
    const std::vector<uint32_t>& array(uint32_t id) const;
    std::vector<uint32_t> snapshot(uint32_t array_id, uint32_t offset, uint32_t length) const;
    uint32_t read(uint32_t id, int32_t index) const;
    void write(uint32_t id, int32_t index, uint32_t task_id);
    uint32_t when_all(uint32_t array_id, class Storage& storage, bool collect_values = true);
    uint32_t when_all_span(uint32_t array_id, uint32_t offset, uint32_t length,
                           Storage& storage, bool collect_values = true);
    uint32_t when_any(uint32_t first, uint32_t second);
    uint32_t when_any_array(uint32_t array_id);
    uint32_t when_any_span(uint32_t array_id, uint32_t offset, uint32_t length);
    const std::vector<uint32_t>& join_inputs(uint32_t child) const;
    const std::vector<uint32_t>& join_roots(uint32_t child) const;
    bool resolve_join(uint32_t child, uint32_t parent, Storage& storage);
    void release_join(uint32_t child);
    std::vector<uint32_t> errors(uint32_t id) const;
private:
    struct Join {
        // Keep input order and duplicates for WhenAll. Notifications use a
        // distinct sorted list so each parent needs only one registration.
        std::vector<uint32_t> inputs;
        std::vector<uint32_t> waiting;
        std::vector<bool> notified;
        uint32_t outstanding = 0;
        uint32_t charge = 0;
        bool race = false;
        bool collect_values = true;
        std::vector<uint32_t> multiplicities;
        std::vector<uint32_t> failed;
    };
    uint32_t start_join(std::vector<uint32_t> inputs, Storage* all, bool collect_values = true);
    void finish_all(uint32_t child, const std::vector<uint32_t>& items, Storage& storage,
                    bool collect_values);
    std::map<uint32_t, Join> joins_;
    std::map<uint32_t, int32_t> task_ids_;
    uint32_t completed_ = 0;
    std::array<uint32_t, 10> integers_{};
    std::array<uint32_t, 2> booleans_{};
    std::array<uint32_t, 2> wide_defaults_{};
    std::vector<Factory> factories_;
    std::vector<Record> tasks_;
    std::vector<std::vector<uint32_t>> arrays_;
    std::map<uint32_t, std::vector<uint32_t>> failures_;
    uint32_t remaining_ = 1u << 20;
};

}  // namespace novaclr::vm::typed
#endif
