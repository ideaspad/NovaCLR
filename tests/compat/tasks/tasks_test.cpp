#include "threading/monitor.h"
#include "threading/task.h"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <string>
#include <thread>

namespace {

using namespace novaclr::threading;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "task check failed at line %d: %s\n", __LINE__, #expr); \
        std::abort(); \
    } \
} while (0)

std::exception_ptr error(const char* message) {
    return std::make_exception_ptr(std::runtime_error(message));
}

const char* status(TaskStatus value) {
    switch (value) {
        case TaskStatus::Pending: return "WaitingForActivation";
        case TaskStatus::Succeeded: return "RanToCompletion";
        case TaskStatus::Faulted: return "Faulted";
        case TaskStatus::Canceled: return "Canceled";
    }
    std::abort();
}

template <typename T>
std::string messages(const Task<T>& task) {
    std::string text;
    for (const auto& ex : task.errors()) {
        try {
            std::rethrow_exception(ex);
        } catch (const std::exception& e) {
            if (!text.empty()) {
                text += ',';
            }
            text += e.what();
        }
    }
    return text;
}

void scheduling() {
    TaskSource<int> source;
    const auto task = source.task();
    auto pump = std::make_shared<TaskQueue>();
    std::string trace;
    const auto append = [&](char label, std::shared_ptr<TaskQueue> queue) {
        return task.continue_with([&, label](const Task<int>& parent) {
            trace += label;
            return parent.get() + 1;
        }, queue);
    };
    const auto a = append('A', pump);
    const auto b = append('B', nullptr);
    const auto c = append('C', pump);
    std::printf("pending %d %d\n", task.status() != TaskStatus::Pending, a.status() != TaskStatus::Pending);
    const bool first = source.try_set_result(41);
    std::printf("published %d %d %s %d %d\n", first, task.get(), trace.c_str(), b.get(),
                a.status() != TaskStatus::Pending);
    const bool duplicate = source.try_set_result(99);
    const bool cancel = source.try_set_canceled();
    const bool fail = source.try_set_errors({error("ignored")});
    std::printf("duplicate %d %d %d %d\n", duplicate, cancel, fail, task.get());
    const auto d = append('D', nullptr);
    const auto e = append('E', pump);
    std::printf("late %s %d %d\n", trace.c_str(), d.get(), e.status() != TaskStatus::Pending);
    while (pump->run_one()) {
        std::printf("step %s\n", trace.c_str());
    }
    std::printf("drained %d\n", a.get() + c.get() + e.get());
    const auto failed = task.continue_with([](const Task<int>&) -> int {
        throw std::runtime_error("child");
    });
    std::printf("child %s %s %s\n", status(failed.status()), messages(failed).c_str(), status(task.status()));
}

void composition() {
    TaskSource<int> canceled, broken, last, source;
    CHECK(source.try_set_result(41));
    const std::vector<Task<int>> inputs{broken.task(), canceled.task(), last.task()};
    const auto merged = when_all(inputs);
    const auto race = when_any(inputs);
    CHECK(canceled.try_set_canceled());
    std::printf("winner %s %s %d\n", status(race.status()), status(race.get().status()),
                race.get() == canceled.task());
    CHECK(last.try_set_errors({error("last")}));
    std::printf("partial %d\n", merged.status() != TaskStatus::Pending);
    CHECK(broken.try_set_errors({error("first"), error("second")}));
    std::printf("errors %s %s\n", status(merged.status()), messages(merged).c_str());
    try {
        (void)merged.get();
    } catch (const std::runtime_error& ex) {
        std::printf("await-fault %s\n", ex.what());
    }
    const auto canceled_all = when_all<int>({canceled.task(), source.task()});
    try {
        (void)canceled_all.get();
    } catch (const TaskCanceled&) {
        std::printf("await-cancel %s\n", status(canceled_all.status()));
    }
    const auto ready = when_any<int>({broken.task(), source.task()});
    std::printf("precompleted %s\n", status(ready.get().status()));
    TaskSource<int> left, right;
    const auto values = when_all<int>({left.task(), right.task(), left.task()});
    CHECK(right.try_set_result(-2));
    CHECK(left.try_set_result(3));
    const auto result = values.get();
    CHECK(result.size() == 3);
    std::printf("ordered %d,%d,%d\n", result[0], result[1], result[2]);
    std::printf("empty-all %zu\n", when_all<int>({}).get().size());
    try {
        (void)when_any<int>({});
    } catch (const std::invalid_argument&) {
        std::puts("empty-any rejected");
    }
}

void join_order() {
    CancellationTokenSource a, b, c;
    const std::array tokens{a.token(), b.token(), c.token()};
    const auto render = [&](const auto& task) -> std::string {
        CHECK(task.status() != TaskStatus::Pending);
        try {
            (void)task.get();
            return "ok";
        } catch (const OperationCanceled& ex) {
            const auto token = std::find(tokens.begin(), tokens.end(), ex.token());
            CHECK(token != tokens.end());
            return "c" + std::to_string(token - tokens.begin());
        } catch (const std::exception& ex) {
            return std::string(ex.what()) + "/" + messages(task);
        }
    };
    for (const auto order : {"012", "021", "102", "120", "201", "210"}) {
        for (const auto mode : {"fff", "cfc", "ccc", "csc", "ssf", "sss"}) {
            for (int ready : {0, 1, 3}) {
                std::array<TaskSource<int>, 3> sources;
                const std::vector<Task<int>> inputs{
                    sources[0].task(), sources[1].task(), sources[2].task(), sources[0].task()};
                const auto complete = [&](int step) {
                    int i = order[step] - '0';
                    if (mode[i] == 'c') {
                        CHECK(sources[i].try_set_canceled(tokens[i]));
                    } else if (mode[i] == 'f') {
                        std::string x = "x" + std::to_string(i), y = "y" + std::to_string(i);
                        CHECK(sources[i].try_set_errors({error(x.c_str()), error(y.c_str())}));
                    } else {
                        CHECK(sources[i].try_set_result(i));
                    }
                };
                for (int step = 0; step < ready; ++step) {
                    complete(step);
                }
                const auto typed = when_all(inputs);
                const auto plain = when_all_completed({inputs[0], inputs[1], inputs[2], inputs[3]});
                const auto any = when_any(inputs);
                const int before = (typed.status() != TaskStatus::Pending)
                    + 2 * (plain.status() != TaskStatus::Pending)
                    + 4 * (any.status() != TaskStatus::Pending);
                for (int step = ready; step < 3; ++step) {
                    complete(step);
                }
                const auto winner = std::find(inputs.begin(), inputs.end(), any.get());
                CHECK(winner != inputs.end());
                std::printf("join %s %s %d %d %s %s %td %s\n", order, mode, ready, before,
                            render(typed).c_str(), render(plain).c_str(), winner - inputs.begin(),
                            render(unwrap(any)).c_str());
            }
        }
    }
    TaskSource<int> number;
    TaskSource<std::string> text;
    const auto mixed = when_all_completed({number.task(), text.task(), number.task()});
    CHECK(text.try_set_errors({error("text")}));
    std::printf("mixed-partial %d\n", mixed.status() != TaskStatus::Pending);
    CHECK(number.try_set_errors({error("number")}));
    std::printf("mixed %s %s\n", render(mixed).c_str(), render(when_all_completed({})).c_str());
}

void joining_races() {
    // A completion-only join must not retain a successful payload while
    // other inputs are still pending.
    TaskSource<int> pending;
    std::weak_ptr<int> lifetime;
    const auto all = [&] {
        TaskSource<std::shared_ptr<int>> producer;
        auto result = when_all_completed({producer.task(), pending.task(), producer.task()});
        auto payload = std::make_shared<int>(23);
        lifetime = payload;
        CHECK(producer.try_set_result(payload));
        return result;
    }();
    CHECK(lifetime.expired() && all.status() == TaskStatus::Pending);
    CHECK(pending.try_set_result(0) && all.status() == TaskStatus::Succeeded);

    // Producers may complete during registration or on either side of it.
    // A pending loser also has an unrelated observer which must remain live.
    TaskSource<int> slow;
    int calls = 0;
    const auto other = slow.task().continue_with([&](const Task<int>&) { return ++calls; });
    for (int round = 0; round < 32; ++round) {
        TaskSource<int> left, right;
        std::promise<void> start;
        auto released = start.get_future().share();
        std::thread first([&] {
            released.wait();
            CHECK(left.try_set_errors({error("A"), error("B")}));
        });
        std::thread second([&] {
            released.wait();
            CHECK(right.try_set_errors({error("C")}));
        });
        if (round % 2 == 0) {
            start.set_value();
        }
        const auto join = when_all_completed({left.task(), right.task()});
        const auto race = when_any<int>({slow.task(), left.task(), right.task(), slow.task()});
        if (round % 2 != 0) {
            start.set_value();
        }
        first.join();
        second.join();
        CHECK(race.get() == left.task() || race.get() == right.task());
        CHECK(join.status() == TaskStatus::Faulted);
        const auto errors = messages(join);
        CHECK(errors == "A,B,C" || errors == "C,A,B");
    }
    CHECK(calls == 0 && slow.try_set_result(1));
    CHECK(other.get() == 1 && calls == 1);
}

void rejection_and_lifetime() {
    TaskSource<int> source;
    try {
        (void)source.task().get();
        CHECK(false);
    } catch (const std::logic_error&) {}
    for (std::size_t count : {0u, 1u}) {
        try {
            (void)source.try_set_errors(std::vector<std::exception_ptr>(count));
            CHECK(false);
        } catch (const std::invalid_argument&) {}
    }
    CHECK(source.task().status() == TaskStatus::Pending);
    const auto child = source.task().continue_with([&](const Task<int>& parent) {
        CHECK(!source.try_set_canceled());
        return parent.continue_with([](const Task<int>& ready) { return ready.get(); }).get();
    });
    CHECK(source.try_set_result(11) && child.get() == 11);

    using Box = std::shared_ptr<int>;
    TaskSource<Box> pending;
    std::weak_ptr<int> lifetime;
    {
        TaskSource<Box> completed;
        const auto race = when_any<Box>({pending.task(), completed.task()});
        auto value = std::make_shared<int>(17);
        lifetime = value;
        CHECK(completed.try_set_result(value));
        CHECK(race.get().get() == value);
    }
    CHECK(lifetime.expired());
    CHECK(pending.try_set_canceled());
}

void concurrent_publication() {
    Monitor gate;
    std::promise<void> start;
    const auto ready = start.get_future().share();
    TaskSource<int> contested;
    std::atomic<int> winners{0};
    int callbacks = 0;
    std::array<TaskSource<int>, 8> sources;
    std::vector<Task<int>> inputs;
    for (const auto& item : sources) {
        inputs.push_back(item.task());
    }
    const auto all = when_all(inputs);
    const auto any = when_any(inputs);
    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < sources.size(); ++i) {
        threads.emplace_back([&, i] {
            ready.wait();
            const auto child = contested.task().continue_with([&](const Task<int>& parent) {
                CHECK(gate.try_enter(10000) == MonitorResult::Ok);
                ++callbacks;
                CHECK(gate.exit() == MonitorResult::Ok);
                return parent.get();
            });
            if (contested.try_set_result(static_cast<int>(i))) {
                ++winners;
            }
            CHECK(sources[i].try_set_result(static_cast<int>(i)));
            (void)child;
        });
    }
    start.set_value();
    for (auto& worker : threads) {
        worker.join();
    }
    CHECK(winners == 1 && callbacks == 8);
    CHECK(all.get() == std::vector<int>({0, 1, 2, 3, 4, 5, 6, 7}));
    const auto winner = any.get();
    CHECK(winner == inputs.at(static_cast<std::size_t>(winner.get())));
}

void long_chain() {
    TaskSource<int> root;
    auto tail = root.task();
    for (int i = 0; i < 8192; ++i) {
        tail = tail.continue_with([](const Task<int>& task) { return task.get() + 1; });
    }
    CHECK(root.try_set_result(0));
    CHECK(tail.get() == 8192);
}

void cancellation() {
    std::string trace;
    const CancellationToken none;
    const auto inert = none.register_callback([&] { trace += "x"; });
    std::printf("none %d %d %d\n", none.can_be_canceled(), none.is_cancellation_requested(), inert.unregister());
    CancellationTokenSource source;
    const auto token = source.token();
    const auto removed = token.register_callback([&] { trace += "x"; });
    const auto copy = removed;
    const bool unregistered = removed.unregister();
    std::printf("unregister %d %d %d\n", unregistered, copy.unregister(), token.can_be_canceled());
    token.register_callback([&] { trace += "A"; });
    const auto skipped = token.register_callback([&] { trace += "x"; });
    CancellationRegistration self;
    self = token.register_callback([&] {
        trace += "B";
        trace += token.is_cancellation_requested() ? "1" : "0";
        trace += skipped.unregister() ? "1" : "0";
        self.dispose();
        source.cancel();
        token.register_callback([&] { trace += "C"; });
        trace += "D";
    });
    token.register_callback([&] { trace += "E"; });
    source.cancel();
    source.cancel();
    std::printf("notify %s %d\n", trace.c_str(), self.unregister());
    const auto late = token.register_callback([&] { trace += "L"; });
    std::printf("late-register %s %d\n", trace.c_str(), late.unregister());
    try {
        token.register_callback([] { throw std::runtime_error("late"); });
    } catch (const std::runtime_error& ex) {
        std::printf("late-error %s\n", ex.what());
    }
    try {
        token.throw_if_cancellation_requested();
    } catch (const OperationCanceled& ex) {
        std::printf("throw-token %d\n", ex.token() == token);
    }
    for (bool first : {false, true}) {
        CancellationTokenSource errors;
        trace.clear();
        errors.token().register_callback([&] { trace += "A"; throw std::runtime_error("a"); });
        errors.token().register_callback([&] { trace += "B"; });
        errors.token().register_callback([&] { trace += "C"; throw std::runtime_error("c"); });
        std::string failures;
        try {
            errors.cancel(first);
        } catch (const CancellationErrors& ex) {
            CHECK(!first);
            for (const auto& failure : ex.errors()) {
                try {
                    std::rethrow_exception(failure);
                } catch (const std::runtime_error& cause) {
                    if (!failures.empty()) {
                        failures += ",";
                    }
                    failures += cause.what();
                }
            }
        } catch (const std::runtime_error& ex) {
            CHECK(first);
            failures = ex.what();
        }
        errors.cancel();
        std::printf("callback-errors %d %s %s\n", first, trace.c_str(), failures.c_str());
    }

    CancellationTokenSource a, b;
    auto linked = CancellationTokenSource::linked({a.token(), b.token(), b.token()});
    auto nested = CancellationTokenSource::linked({linked.token()});
    TaskSource<int> task;
    int calls = 0;
    nested.token().register_callback([&] { ++calls; });
    const auto cancel_task = task.cancel_on(nested.token());
    b.cancel();
    std::printf("linked %d %d %s %d\n", a.is_cancellation_requested(), linked.is_cancellation_requested(),
                status(task.task().status()), calls);
    cancel_task.dispose();
    a.cancel();
    auto already = CancellationTokenSource::linked({a.token(), none});
    std::printf("linked-late %d %d\n", already.is_cancellation_requested(), calls);

    CancellationTokenSource parent;
    auto manual = CancellationTokenSource::linked({parent.token()});
    manual.cancel();
    std::printf("manual %d %d\n", manual.is_cancellation_requested(), parent.is_cancellation_requested());
    auto detached = CancellationTokenSource::linked({parent.token()});
    const auto saved = detached.token();
    saved.register_callback([&] { ++calls; });
    detached.dispose();
    detached.dispose();
    parent.cancel();
    saved.register_callback([&] { ++calls; });
    std::printf("detached %d %d %d\n", saved.can_be_canceled(), saved.is_cancellation_requested(), calls);
    try {
        detached.cancel();
    } catch (const CancellationSourceDisposed&) {
        std::puts("disposed-cancel rejected");
    }
    try {
        (void)detached.token();
    } catch (const CancellationSourceDisposed&) {
        std::puts("disposed-token rejected");
    }
    try {
        (void)CancellationTokenSource::linked({});
    } catch (const std::invalid_argument&) {
        std::puts("empty-linked rejected");
    }
    source.dispose();
    token.register_callback([&] { ++calls; });
    std::printf("disposed-requested %d %d\n", token.is_cancellation_requested(), calls);
}

void cancellation_races() {
    CancellationTokenSource source;
    const auto token = source.token();
    std::promise<void> started, resume, disposing;
    std::atomic<bool> finished{false};
    const auto registration = token.register_callback([&] {
        started.set_value();
        resume.get_future().wait();
        finished = true;
    });
    std::thread canceler([&] { source.cancel(); });
    started.get_future().wait();
    CHECK(!registration.unregister());
    // A second cancellation must not wait on the first callback.
    source.cancel();
    std::thread disposer([&] {
        disposing.set_value();
        registration.dispose();
        CHECK(finished);
    });
    disposing.get_future().wait();
    const auto caller = std::this_thread::get_id();
    bool immediate = false;
    token.register_callback([&] { immediate = std::this_thread::get_id() == caller; });
    CHECK(immediate);
    resume.set_value();
    disposer.join();
    canceler.join();

    CancellationTokenSource left, right;
    auto linked = CancellationTokenSource::linked({left.token(), right.token()});
    TaskSource<int> winner;
    const auto cancellation = winner.cancel_on(linked.token());
    CHECK(winner.try_set_result(29));
    std::atomic<int> count{0};
    std::promise<void> start;
    auto ready = start.get_future().share();
    std::vector<std::thread> threads;
    for (int i = 0; i < 8; ++i) {
        threads.emplace_back([&, i] {
            ready.wait();
            linked.token().register_callback([&] { ++count; });
            (i % 2 ? left : right).cancel();
        });
    }
    start.set_value();
    for (auto& worker : threads) {
        worker.join();
    }
    CHECK(count == 8 && winner.task().get() == 29);
    cancellation.dispose();
}

template <typename T>
bool matches(const Task<T>& task, const CancellationToken& token) {
    try {
        (void)task.get();
    } catch (const TaskCanceled& ex) {
        return ex.token() == token;
    }
    return false;
}

void waiting() {
    CancellationTokenSource a, b, pre;
    pre.cancel();
    TaskSource<int> original;
    const auto src = original.task();
    std::printf("wait-none %d\n", src.wait_async({}) == src);
    const auto early = src.wait_async(pre.token());
    std::printf("wait-early %s %d %d\n", status(early.status()), matches(early, pre.token()),
                src.status() != TaskStatus::Pending);
    const auto left = src.wait_async(a.token());
    const auto right = src.wait_async(b.token());
    std::printf("split %d %d %d\n", !(left == src), !(left == right), right.status() != TaskStatus::Pending);
    a.cancel();
    std::printf("split-cancel %d %d %d\n", matches(left, a.token()), right.status() != TaskStatus::Pending,
                src.status() != TaskStatus::Pending);
    CHECK(original.try_set_result(42));
    b.cancel();
    std::printf("split-finish %d %d %d\n", right.get(), matches(left, a.token()), src.get());
    std::printf("done-first %d %d\n", src.wait_async(pre.token()) == src, src.wait_async(pre.token()).get());

    CancellationTokenSource active;
    TaskSource<int> failed, canceled;
    const auto failed_wait = failed.task().wait_async(active.token());
    CHECK(failed.try_set_errors({error("first"), error("next")}));
    std::printf("wait-fault %s %s\n", status(failed_wait.status()), messages(failed_wait).c_str());
    const auto canceled_wait = canceled.task().wait_async(active.token());
    CHECK(canceled.try_set_canceled(b.token()));
    std::printf("wait-parent %d %d\n", matches(canceled_wait, b.token()), active.is_cancellation_requested());
    std::printf("all-token %d\n", matches(when_all<int>({left, canceled.task()}), a.token()));
    std::printf("any-token %d\n", matches(unwrap(when_any<int>({canceled.task(), left})), b.token()));

    TaskSource<Task<int>> outer, outer_error, outer_cancel;
    TaskSource<int> inner;
    const auto proxy = unwrap(outer.task());
    std::printf("unwrap-start %d\n", proxy.status() != TaskStatus::Pending);
    CHECK(outer.try_set_result(inner.task()));
    std::printf("unwrap-pending %d %d\n", proxy.status() != TaskStatus::Pending,
                unwrap(outer.task()) == inner.task());
    CHECK(inner.try_set_result(33));
    std::printf("unwrap-value %d\n", proxy.get());
    const auto fault = unwrap(outer_error.task());
    CHECK(outer_error.try_set_errors({error("a"), error("b")}));
    std::printf("outer-fault %s\n", messages(fault).c_str());
    const auto stop = unwrap(outer_cancel.task());
    CHECK(outer_cancel.try_set_canceled(a.token()));
    std::printf("outer-token %d\n", matches(stop, a.token()));
    auto pump = std::make_shared<TaskQueue>();
    const auto queued_fault = unwrap(src.continue_with([&](const Task<int>&) { return failed.task(); }, pump));
    const auto queued_cancel = unwrap(src.continue_with([&](const Task<int>&) { return canceled.task(); }, pump));
    std::printf("queued-unwrap %d %d\n", queued_fault.status() != TaskStatus::Pending,
                queued_cancel.status() != TaskStatus::Pending);
    CHECK(pump->run_one());
    std::printf("inner-fault %s %d\n", messages(queued_fault).c_str(), queued_cancel.status() != TaskStatus::Pending);
    CHECK(pump->run_one());
    std::printf("inner-token %d\n", matches(queued_cancel, b.token()));
    CHECK(!pump->run_one());
}

void waiting_races() {
    CancellationTokenSource active;
    std::weak_ptr<int> lifetime;
    {
        TaskSource<std::shared_ptr<int>> parent;
        const auto wait = parent.task().wait_async(active.token());
        CHECK(parent.try_set_result(std::make_shared<int>(11)));
        lifetime = wait.get();
        CHECK(!lifetime.expired());
    }
    // A callback left on the still-live token would retain the proxy result.
    CHECK(lifetime.expired());
    TaskSource<int> empty, destination;
    try {
        (void)destination.try_set_from_task(empty.task());
        CHECK(false);
    } catch (const std::invalid_argument&) {}
    CHECK(destination.task().status() == TaskStatus::Pending);
    for (int round = 0; round < 16; ++round) {
        CancellationTokenSource cancel;
        const auto token = cancel.token();
        TaskSource<int> parent;
        const auto wait = parent.task().wait_async(token);
        std::atomic<int> calls{0};
        const auto child = wait.continue_with([&](const Task<int>&) { return ++calls; });
        std::promise<void> start;
        auto ready = start.get_future();
        std::thread worker([&] {
            ready.wait();
            cancel.cancel();
        });
        start.set_value();
        CHECK(parent.try_set_result(round));
        worker.join();
        CHECK(parent.task().get() == round && calls == 1 && child.get() == 1);
        if (wait.status() == TaskStatus::Canceled) {
            CHECK(matches(wait, token));
        } else {
            CHECK(wait.get() == round);
        }
    }
}

template <typename T>
void report_cancellation(const char* name, const Task<T>& task, const CancellationToken& token) {
    CHECK(task.status() == TaskStatus::Canceled && task.errors().empty());
    try {
        (void)task.get();
        CHECK(false);
    } catch (const TaskCanceled& ex) {
        std::printf("%s TaskCanceledException %d\n", name, ex.token() == token);
    } catch (const OperationCanceled& ex) {
        std::printf("%s OperationCanceledException %d\n", name, ex.token() == token);
    }
}

void continuations() {
    const auto pump = std::make_shared<TaskQueue>();
    AsyncLocal<int> local;
    int calls = 0;
    const auto invoke = [&](const Task<int>&) {
        ++calls;
        const int value = local.get();
        local.set(91);
        return value;
    };
    CancellationTokenSource active;
    const auto token = active.token();
    const ContinuationOptions conditions[] = {
        {token, false, false, true, true}, {token, false, true, false, true},
        {token, false, true, true, false}, {token, false, true, false, false},
        {token, false, false, true, false}, {token, false, false, false, true}
    };
    for (const auto end : {TaskStatus::Succeeded, TaskStatus::Faulted, TaskStatus::Canceled}) {
        TaskSource<int> source;
        std::vector<Task<int>> children;
        for (const auto& condition : conditions) {
            local.set(local.get() + 1);
            children.push_back(source.task().continue_with(invoke, pump, condition));
        }
        if (end == TaskStatus::Succeeded) {
            CHECK(source.try_set_result(1));
        } else if (end == TaskStatus::Faulted) {
            CHECK(source.try_set_errors({error("parent")}));
        } else {
            CHECK(source.try_set_canceled());
        }
        int before = 0;
        for (const auto& child : children) {
            before += child.status() == TaskStatus::Canceled;
        }
        while (pump->run_one()) {}
        std::string trace;
        for (const auto& child : children) {
            if (!trace.empty()) {
                trace += ',';
            }
            if (child.status() == TaskStatus::Canceled) {
                trace += matches(child, token) ? "c1" : "c0";
            } else {
                trace += std::to_string(child.get());
            }
        }
        std::printf("filters %s %d %s %d %d\n", status(end), before, trace.c_str(), calls, local.get());
    }
    TaskSource<int> ready;
    CHECK(ready.try_set_result(1));
    try {
        (void)ready.task().continue_with(invoke, pump, {token, false, true, true, true});
        CHECK(false);
    } catch (const std::invalid_argument&) {
        std::puts("filters rejected");
    }
    CancellationTokenSource orphan;
    const auto unowned = TaskSource<int>().task().continue_with(invoke, pump, {orphan.token()});
    orphan.cancel();
    std::printf("unowned %s %d\n", status(unowned.status()),
                unowned.status() == TaskStatus::Canceled && matches(unowned, orphan.token()));
    for (bool lazy : {false, true}) {
        for (int stage = 0; stage < 4; ++stage) {
            CancellationTokenSource cancel;
            TaskSource<int> source;
            if (stage == 0) {
                cancel.cancel();
            }
            const auto child = source.task().continue_with(invoke, pump, {cancel.token(), lazy});
            if (stage == 1) {
                cancel.cancel();
            }
            const bool before = child.status() == TaskStatus::Canceled;
            CHECK(source.try_set_result(1));
            if (stage == 2) {
                cancel.cancel();
            }
            const bool scheduled = child.status() == TaskStatus::Canceled;
            (void)pump->run_one();
            if (stage == 3) {
                cancel.cancel();
            }
            const bool same = child.status() == TaskStatus::Canceled && matches(child, cancel.token());
            std::printf("cancel-child %d %d %d %d %s %d %d\n", lazy, stage, before, scheduled,
                        status(child.status()), same, calls);
        }
    }
    CancellationTokenSource running;
    const auto cooperative = ready.task().continue_with([&](const Task<int>&) {
        running.cancel();
        running.token().throw_if_cancellation_requested();
        return 0;
    }, {}, {running.token()});
    report_cancellation("cancel-running Canceled", cooperative, running.token());
    CancellationTokenSource ignored;
    const auto result = ready.task().continue_with([&](const Task<int>&) {
        ignored.cancel();
        return 17;
    }, {}, {ignored.token()});
    const auto mismatch = ready.task().continue_with([&](const Task<int>&) -> int {
        throw OperationCanceled(ignored.token());
    }, {}, {token});
    const auto dormant = ready.task().continue_with([&](const Task<int>&) -> int {
        throw OperationCanceled(token);
    }, {}, {token});
    std::printf("cancel-ignore %d %s %s\n", result.get(), status(mismatch.status()), status(dormant.status()));
}

void uncaptured() {
    auto first = ExecutionContext::suppress_flow();
    ExecutionContext::restore_flow();
    try {
        first.undo();
        CHECK(false);
    } catch (const std::logic_error&) {
        std::puts("undo-restored rejected");
    }
    auto second = ExecutionContext::suppress_flow();
    first.undo();
    std::printf("undo-again %d\n", ExecutionContext::is_flow_suppressed());
    try {
        second.undo();
        CHECK(false);
    } catch (const std::logic_error&) {
        std::puts("undo-stale rejected");
    }

    CancellationTokenSource cancel;
    AsyncLocal<int> local;
    std::string trace;
    auto record = [&](int next) {
        trace += std::to_string(local.get());
        local.set(next);
    };
    local.set(1);
    cancel.token().register_callback([&] { record(7); });
    local.set(2);
    cancel.token().unsafe_register([&] { record(6); });
    local.set(3);
    cancel.token().register_callback([&] { record(8); });
    local.set(4);
    cancel.cancel();
    std::printf("unsafe-order %s %d\n", trace.c_str(), local.get());
    cancel.token().unsafe_register([&] { record(9); });
    std::printf("unsafe-late %s %d\n", trace.c_str(), local.get());

    const auto pump = std::make_shared<TaskQueue>();
    for (bool synchronous : {false, true}) {
        auto sync = std::make_shared<SynchronizationContext>();
        SynchronizationContext::set_current(sync);
        local.set(10);
        TaskSource<int> source;
        const auto child = [&] {
            const auto control = ExecutionContext::suppress_flow();
            return source.task().continue_with([&](const Task<int>&) {
                const int seen = local.get() + 100 * (SynchronizationContext::current() == sync);
                local.set(42);
                SynchronizationContext::set_current(nullptr);
                return seen;
            }, synchronous ? nullptr : pump);
        }();
        local.set(23);
        CHECK(source.try_set_result(1));
        (void)pump->run_one();
        std::printf("uncaptured %d %d %d %d\n", synchronous, child.get(), local.get(),
                    !SynchronizationContext::current());
    }
}

void continuation_races() {
    // Cancellation must release a captured delegate even when its producer
    // never completes. No work should remain on the synchronization queue.
    const auto target = std::make_shared<SynchronizationContext>();
    SynchronizationContext::set_current(target);
    TaskSource<int> pending;
    CancellationTokenSource abort;
    auto held = std::make_shared<int>(42);
    const std::weak_ptr<int> lifetime = held;
    const auto child = pending.task().continue_on_current(
        [held](const Task<int>&) { return std::to_string(*held); }, false, {abort.token()});
    held.reset();
    CHECK(!lifetime.expired());
    abort.cancel();
    CHECK(matches(child, abort.token()) && lifetime.expired());
    CHECK(pending.try_set_result(1) && !target->run_one());
    SynchronizationContext::set_current(nullptr);

    for (int round = 0; round < 32; ++round) {
        TaskSource<int> source;
        CancellationTokenSource cancel;
        const auto token = cancel.token();
        std::atomic<int> calls{0};
        std::promise<void> start;
        auto released = start.get_future().share();
        std::thread producer([&] {
            released.wait();
            CHECK(source.try_set_result(round));
        });
        std::thread other([&] {
            released.wait();
            cancel.cancel();
        });
        start.set_value();
        const auto observed = source.task().continue_with([&](const Task<int>& parent) {
            ++calls;
            return parent.get();
        }, {}, {token});
        other.join();
        producer.join();
        if (calls == 0) {
            CHECK(matches(observed, token));
        } else {
            CHECK(calls == 1 && observed.get() == round);
        }
    }
}

void scheduled_cancellation() {
    CancellationTokenSource pending, pre, running, ignored, untouched, foreign;
    pre.cancel();
    std::promise<void> began, resume;
    std::string trace;
    int calls = 0;
    TaskExecutor single(1, 8);
    const auto blocker = single.submit([&](const CancellationToken&) {
        trace += "A";
        began.set_value();
        resume.get_future().wait();
        return 1;
    });
    began.get_future().wait();
    const auto skipped = single.submit([&](const CancellationToken&) { return ++calls; }, pending.token());
    const auto early = single.submit([&](const CancellationToken&) { return ++calls; }, pre.token());
    pending.cancel();
    std::printf("queued-cancel %d %d %d\n", skipped.status() != TaskStatus::Pending,
                early.status() != TaskStatus::Pending, calls);
    const auto cooperative = single.submit([&](const CancellationToken& token) {
        trace += "B";
        running.cancel();
        token.throw_if_cancellation_requested();
        return 2;
    }, running.token());
    const auto returned = single.submit([&](const CancellationToken&) {
        trace += "C";
        ignored.cancel();
        return 3;
    }, ignored.token());
    const auto wrong = single.submit([&](const CancellationToken&) -> int {
        trace += "D";
        foreign.cancel();
        throw OperationCanceled(pre.token());
    }, foreign.token());
    const auto not_requested = single.submit([](const CancellationToken& token) -> int {
        throw OperationCanceled(token);
    }, untouched.token());
    const auto failed = single.submit([](const CancellationToken&) -> int {
        throw std::runtime_error("worker");
    });
    const auto last = single.submit([&](const CancellationToken&) { trace += "E"; return 5; });
    single.close();
    resume.set_value();
    single.join();
    std::printf("drain %s %d %d %d\n", trace.c_str(), blocker.get(), last.get(), calls);
    std::printf("skip %s %s\n", status(skipped.status()), status(early.status()));
    report_cancellation("skipped-token", skipped, pending.token());
    report_cancellation("cooperative", cooperative, running.token());
    report_cancellation("combined-token", when_all<int>({cooperative, skipped}), running.token());
    report_cancellation("completion-token", when_all_completed({cooperative, skipped}), running.token());
    std::printf("ignored %s %d\n", status(returned.status()), returned.get());
    std::printf("mismatch %s %s\n", status(wrong.status()), status(not_requested.status()));
    std::printf("worker-fault %s %s\n", status(failed.status()), messages(failed).c_str());
}

void parallel_composition() {
    std::promise<void> arrived_a, arrived_b, left, right, published;
    TaskExecutor pair(2, 2);
    auto a = pair.submit([&](const CancellationToken&) {
        arrived_a.set_value();
        left.get_future().wait();
        return 17;
    });
    auto b = pair.submit([&](const CancellationToken&) {
        arrived_b.set_value();
        right.get_future().wait();
        return 26;
    });
    const auto all = when_all<int>({a, b});
    const auto any = when_any<int>({a, b});
    const auto observed = any.continue_with([&](const Task<Task<int>>& winner) {
        published.set_value();
        return winner.get().get();
    });
    arrived_a.get_future().wait();
    arrived_b.get_future().wait();
    std::printf("parallel %d %d\n", a.status() != TaskStatus::Pending, b.status() != TaskStatus::Pending);
    right.set_value();
    published.get_future().wait();
    std::printf("parallel-first %d %d\n", any.get() == b, all.status() != TaskStatus::Pending);
    left.set_value();
    pair.join();
    const auto values = all.get();
    CHECK(observed.get() == 26 && values.size() == 2);
    std::printf("parallel-all %d,%d\n", values[0], values[1]);
}

void queue_boundaries() {
    for (const auto count : {0u, 1u}) {
        try {
            TaskExecutor invalid(count, 1u - count);
            CHECK(false);
        } catch (const std::invalid_argument&) {}
    }
    std::promise<void> ready, unblock;
    TaskExecutor pool(1, 1);
    const auto worker = pool.submit([&](const CancellationToken&) {
        try {
            pool.join();
            CHECK(false);
        } catch (const std::logic_error&) {}
        ready.set_value();
        unblock.get_future().wait();
        return 3;
    });
    ready.get_future().wait();
    const auto item = pool.submit([](const CancellationToken&) { return 4; });
    try {
        (void)pool.submit([](const CancellationToken&) { return 5; });
        CHECK(false);
    } catch (const std::overflow_error&) {}
    pool.close();
    try {
        (void)pool.submit([](const CancellationToken&) { return 6; });
        CHECK(false);
    } catch (const std::logic_error&) {}
    unblock.set_value();
    pool.join();
    pool.join();
    CHECK(worker.get() == 3 && item.get() == 4);
}

void concurrent_submission() {
    TaskExecutor pool(3, 128);
    std::array<std::thread, 4> producers;
    std::array<std::vector<Task<int>>, 4> jobs;
    std::promise<void> start;
    const auto ready = start.get_future().share();
    std::atomic<int> calls{0};
    for (std::size_t i = 0; i < producers.size(); ++i) {
        producers[i] = std::thread([&, i] {
            ready.wait();
            for (int j = 0; j < 32; ++j) {
                jobs[i].push_back(pool.submit([&, i, j](const CancellationToken&) {
                    ++calls;
                    return static_cast<int>(i) * 32 + j;
                }));
            }
        });
    }
    start.set_value();
    for (auto& producer : producers) {
        producer.join();
    }
    pool.join();
    CHECK(calls == 128);
    int expected = 0;
    for (const auto& batch : jobs) {
        for (const auto& job : batch) {
            CHECK(job.get() == expected++);
        }
    }

    // One worker can submit to itself and return the nested task. Unwrap
    // must not block the only worker needed to run the second delegate.
    TaskExecutor single(1, 1);
    std::promise<void> submitted;
    const auto result = unwrap(single.submit([&](const CancellationToken&) {
        auto nested = single.submit([](const CancellationToken&) { return 71; });
        submitted.set_value();
        return nested;
    }));
    submitted.get_future().wait();
    single.join();
    CHECK(result.get() == 71);
}

void context_flow() {
    AsyncLocal<int> value, other;
    TaskExecutor single(1, 8);
    std::printf("local-default %d %d\n", value.get(), other.get());
    value.set(11);
    other.set(22);
    const auto saved = ExecutionContext::capture().value();
    value.set(33);
    try {
        saved.run([&] {
            std::printf("local-snapshot %d %d\n", value.get(), other.get());
            value.set(44);
            const auto inner = ExecutionContext::capture().value();
            value.set(55);
            inner.run([&] {
                std::printf("local-nested %d\n", value.get());
                value.set(66);
                other.set(77);
            });
            std::printf("local-back %d %d\n", value.get(), other.get());
            throw std::logic_error("unwind");
        });
    } catch (const std::logic_error& ex) {
        CHECK(std::string(ex.what()) == "unwind");
        std::printf("local-unwind %d %d\n", value.get(), other.get());
    }
    saved.run([&] { std::printf("local-reuse %d %d\n", value.get(), other.get()); });
    {
        const auto outer = ExecutionContext::suppress_flow();
        std::printf("flow-off %d %d %d\n", ExecutionContext::is_flow_suppressed(),
                    !ExecutionContext::capture(), value.get());
        {
            const auto nested = ExecutionContext::suppress_flow();
            CHECK(ExecutionContext::is_flow_suppressed());
        }
        std::printf("flow-nested %d\n", ExecutionContext::is_flow_suppressed());
        saved.run([&] {
            std::printf("flow-explicit %d %d\n", ExecutionContext::is_flow_suppressed(), value.get());
        });
        value.set(34);
        std::printf("flow-still %d %d\n", ExecutionContext::is_flow_suppressed(), value.get());
    }
    std::printf("flow-restored %d %d\n", ExecutionContext::is_flow_suppressed(), value.get());
    try {
        ExecutionContext::restore_flow();
    } catch (const std::logic_error&) {
        std::puts("flow-invalid rejected");
    }
    auto control = ExecutionContext::suppress_flow();
    bool rejected = false;
    std::thread wrong_thread([&] {
        try {
            control.undo();
        } catch (const std::logic_error&) {
            rejected = true;
        }
    });
    wrong_thread.join();
    std::printf("flow-owner %d %d\n", rejected, ExecutionContext::is_flow_suppressed());
    control.undo();

    auto pump = std::make_shared<TaskQueue>();
    TaskSource<int> source;
    value.set(1);
    const auto immediate = source.task().continue_with([&](const Task<int>&) {
        const int old = value.get();
        value.set(101);
        return old;
    });
    value.set(2);
    const auto queued = source.task().continue_with([&](const Task<int>&) { return value.get(); }, pump);
    const auto suppressed = [&] {
        const auto guard = ExecutionContext::suppress_flow();
        return source.task().continue_with([&](const Task<int>&) { return value.get(); }, pump);
    }();
    value.set(91);
    CHECK(source.try_set_result(10));
    std::printf("context-inline %d %d\n", immediate.get(), value.get());
    value.set(92);
    CHECK(pump->run_one() && pump->run_one());
    std::printf("context-queued %d %d %d\n", queued.get(), suppressed.get(), value.get());

    CancellationTokenSource cancel;
    int seen = -1;
    value.set(4);
    cancel.token().register_callback([&] { seen = value.get(); value.set(104); });
    value.set(94);
    cancel.cancel();
    std::printf("context-callback %d %d\n", seen, value.get());
    cancel.token().register_callback([&] { seen = value.get(); value.set(105); });
    std::printf("context-late %d %d\n", seen, value.get());
    CancellationTokenSource second;
    {
        const auto guard = ExecutionContext::suppress_flow();
        second.token().register_callback([&] { seen = value.get(); value.set(106); });
    }
    value.set(96);
    second.cancel();
    std::printf("context-no-capture %d %d\n", seen, value.get());

    std::promise<void> release, submitted;
    const auto blocker = single.submit([&](const CancellationToken&) {
        release.get_future().wait();
        return 0;
    });
    value.set(7);
    const auto before = single.submit([&](const CancellationToken&) { return value.get(); });
    const auto hidden = [&] {
        const auto guard = ExecutionContext::suppress_flow();
        return single.submit([&](const CancellationToken&) {
            return value.get() + (ExecutionContext::is_flow_suppressed() ? 100 : 0);
        });
    }();
    value.set(8);
    const auto failure = single.submit([&](const CancellationToken&) -> int {
        value.set(108);
        throw std::runtime_error("worker-context");
    });
    value.set(9);
    std::optional<Task<int>> child;
    const auto parent = single.submit([&](const CancellationToken&) {
        const int old = value.get();
        value.set(109);
        child = single.submit([&](const CancellationToken&) { return value.get(); });
        submitted.set_value();
        value.set(119);
        return old;
    });
    value.set(99);
    release.set_value();
    submitted.get_future().wait();
    single.join();
    CHECK(blocker.get() == 0 && child);
    std::printf("worker-capture %d %d %d\n", before.get(), hidden.get(), value.get());
    std::printf("worker-restore %d %d %s %d\n", parent.get(), child->get(),
                status(failure.status()), value.get());
    value.clear();
    other.clear();
    CHECK(value.get() == 0 && other.get() == 0);
}

void notifications() {
    std::string changes;
    using Change = AsyncLocal<int>::Change;
    const auto record = [&](const char* id, const Change& args) {
        if (!changes.empty()) {
            changes += ',';
        }
        changes += id + std::to_string(args.previous) + ">" + std::to_string(args.current)
                 + "/" + std::to_string(args.context_changed);
    };
    const auto flush = [&](const char* label) {
        std::printf("%s %s\n", label, changes.c_str());
        changes.clear();
    };
    AsyncLocal<int> a([&](const Change& args) { record("a", args); });
    AsyncLocal<int> b([&](const Change& args) { record("b", args); });
    AsyncLocal<int> c([&](const Change& args) { record("c", args); });
    const auto shared = std::make_shared<int>(1);
    AsyncLocal<std::shared_ptr<int>> reference([&](const auto& args) {
        record("", {args.previous == shared, args.current == shared, args.context_changed});
    });
    std::optional<AsyncLocal<int>> reentrant;
    reentrant.emplace([&](const Change& args) {
        record("r", args);
        if (!args.context_changed && reentrant->get() == 8) {
            reentrant->set(9);
        }
        if (!args.context_changed && args.current == 10) {
            throw std::runtime_error("handler");
        }
    });
    const auto empty = ExecutionContext::capture().value();
    empty.run([&] {
        a.set(0);
        a.set(3);
        a.set(3);
        b.set(4);
        const auto pair = ExecutionContext::capture().value();
        flush("notify-write");
        a.set(5);
        c.set(6);
        flush("notify-add");
        try {
            pair.run([&] {
                flush("notify-enter");
                b.set(7);
                empty.run([&] { flush("notify-empty"); });
                flush("notify-reenter");
                throw std::runtime_error("unwind");
            });
        } catch (const std::runtime_error& ex) {
            CHECK(std::string(ex.what()) == "unwind");
            flush("notify-exit");
        }
        ExecutionContext::capture()->run([] {});
        std::printf("notify-identical %zu %d %d %d\n", changes.size(), a.get(), b.get(), c.get());
        reference.set(nullptr);
        reference.set(shared);
        reference.set(shared);
        reference.set(nullptr);
        reference.set(nullptr);
        flush("notify-ref");
        reentrant->set(8);
        flush("notify-reentrant");
        try {
            reentrant->set(10);
        } catch (const std::runtime_error& ex) {
            std::printf("notify-error %s %d\n", ex.what(), reentrant->get());
        }
        reentrant->set(11);
        flush("notify-recover");
    });
    CHECK(a.get() == 0 && reentrant->get() == 0);
}

void notification_boundaries() {
    std::string changes;
    AsyncLocal<int> local([&](const auto& args) {
        if (!changes.empty()) {
            changes += ',';
        }
        changes += std::to_string(args.previous) + ">" + std::to_string(args.current)
                 + "/" + std::to_string(args.context_changed);
    });
    ExecutionContext::capture()->run([&] {
        local.set(30);
        auto control = ExecutionContext::suppress_flow();
        TaskExecutor pool(1, 1);
        control.undo();
        const auto work = pool.submit([&](const CancellationToken&) -> int {
            local.set(31);
            throw std::runtime_error("worker");
        });
        pool.join();
        std::printf("notify-worker %s %d %s\n", status(work.status()), local.get(), changes.c_str());
        changes.clear();
        CancellationTokenSource source;
        source.token().register_callback([&] {
            local.set(33);
            throw std::runtime_error("cancel");
        });
        local.set(32);
        try {
            source.cancel();
        } catch (const CancellationErrors& ex) {
            CHECK(ex.errors().size() == 1);
            try {
                std::rethrow_exception(ex.errors().front());
            } catch (const std::runtime_error& inner) {
                std::printf("notify-cancel %s %d %s\n", inner.what(), local.get(), changes.c_str());
            }
        }
    });
}

void switch_failure() {
    // Native-only containment for invalid throwing context-switch callbacks.
    const auto base = ExecutionContext::capture().value();
    AsyncLocal<int> local([](const auto& args) {
        if (args.context_changed) {
            throw std::runtime_error("switch");
        }
    });
    std::optional<ExecutionContext> saved;
    base.run([&] {
        try {
            base.run([&] {
                local.set(1);
                throw std::runtime_error("body");
            });
            CHECK(false);
        } catch (const std::runtime_error& ex) {
            CHECK(std::string(ex.what()) == "body" && local.get() == 0);
        }
        try {
            base.run([&] {
                local.set(2);
                saved = ExecutionContext::capture();
            });
            CHECK(false);
        } catch (const std::runtime_error& ex) {
            CHECK(std::string(ex.what()) == "switch" && local.get() == 0);
        }
    });
    CHECK(saved);
    try {
        saved->run([] { CHECK(false); });
        CHECK(false);
    } catch (const std::runtime_error& ex) {
        CHECK(std::string(ex.what()) == "switch" && local.get() == 0);
    }
}

void synchronization() {
    using Sync = SynchronizationContext;
    TaskSource<int> source;
    try {
        (void)source.task().continue_on_current([](const Task<int>&) { return 0; });
        CHECK(false);
    } catch (const std::logic_error&) {
        std::puts("sync-missing rejected");
    }
    const auto first = std::make_shared<Sync>();
    const auto other = std::make_shared<Sync>();
    AsyncLocal<int> value;
    value.set(12);
    Sync::set_current(first);
    const auto captured = ExecutionContext::capture().value();
    Sync::set_current(other);
    value.set(13);
    try {
        captured.run([&] {
            std::printf("sync-enter %d %d\n", Sync::current() == other, value.get());
            Sync::set_current(nullptr);
            throw std::runtime_error("restore");
        });
    } catch (const std::runtime_error& ex) {
        CHECK(std::string(ex.what()) == "restore");
        std::printf("sync-exit %d %d\n", Sync::current() == other, value.get());
    }
    Sync::set_current(first);
    const auto attach = [&](bool synchronous, bool fail = false) {
        return source.task().continue_on_current([&, fail](const Task<int>& parent) {
            const int result = parent.get() + value.get() + 100 * (Sync::current() == first);
            value.set(70);
            Sync::set_current(nullptr);
            if (fail) {
                throw std::runtime_error("sync-body");
            }
            return result;
        }, synchronous);
    };
    const auto queued = attach(false);
    value.set(14);
    const auto same = attach(true);
    const auto failed = attach(false, true);
    value.set(15);
    CHECK(source.try_set_result(2));
    std::printf("sync-inline %d %d %d %d\n", same.get(), queued.status() != TaskStatus::Pending,
                Sync::current() == first, value.get());
    const bool posted = first->run_one();
    std::printf("sync-post %d %d %d %d\n", posted, queued.get(), failed.status() != TaskStatus::Pending,
                value.get());
    CHECK(first->run_one());
    std::printf("sync-fault %s %s %d %d\n", status(failed.status()), messages(failed).c_str(),
                Sync::current() == first, value.get());
    TaskSource<int> foreign;
    const auto pending = foreign.task().continue_on_current([&](const Task<int>&) {
        return value.get() + 100 * (Sync::current() == other);
    }, true);
    bool isolated = false;
    std::thread producer([&] {
        isolated = !Sync::current();
        CHECK(foreign.try_set_result(0));
    });
    producer.join();
    std::printf("sync-cross %d %d %d\n", isolated, pending.status() != TaskStatus::Pending,
                other->run_one());
    Sync::set_current(other);
    value.set(16);
    CHECK(first->run_one());
    std::printf("sync-pump %d %d %d %d\n", pending.get(), value.get(), Sync::current() == other,
                first->run_one());
    Sync::set_current(nullptr);
}

void worker_ambient(bool suppress_start) {
    using Sync = SynchronizationContext;
    AsyncLocal<int> local;
    const auto mark = std::make_shared<Sync>();
    const auto read = [&] {
        return local.get() + 100 * (Sync::current() == mark)
             + 1000 * ExecutionContext::is_flow_suppressed();
    };
    local.set(11);
    std::optional<TaskExecutor> pool;
    if (suppress_start) {
        const auto guard = ExecutionContext::suppress_flow();
        pool.emplace(1, 8);
    } else {
        pool.emplace(1, 8);
    }
    const auto hidden = [&](auto body) {
        const auto guard = ExecutionContext::suppress_flow();
        return pool->submit([body](const CancellationToken&) { return body(); });
    };
    local.set(41);
    const auto first = hidden([&] {
        const auto seen = read();
        local.set(22);
        Sync::set_current(mark);
        return seen;
    });
    const auto normal = pool->submit([&](const CancellationToken&) {
        const auto seen = read();
        local.set(23);
        Sync::set_current(nullptr);
        return seen;
    });
    const auto failure = pool->submit([&](const CancellationToken&) -> int {
        local.set(24);
        Sync::set_current(nullptr);
        throw std::logic_error("captured");
    });
    const auto restored = hidden(read);
    TaskSource<int> source;
    local.set(77);
    const auto flowed = source.task().continue_with([&](const Task<int>&) {
        const auto seen = read();
        local.set(55);
        return seen;
    });
    const auto direct = [&] {
        const auto guard = ExecutionContext::suppress_flow();
        return source.task().continue_with([&](const Task<int>&) {
            const auto seen = read();
            local.set(33);
            return seen;
        });
    }();
    const auto fire = hidden([&] {
        CHECK(source.try_set_result(1));
        return read();
    });
    const auto after = hidden(read);
    const auto direct_failure = hidden([&]() -> int {
        local.set(66);
        Sync::set_current(nullptr);
        throw std::runtime_error("uncaptured");
    });
    const auto final = hidden(read);
    pool->join();
    std::printf("worker-start %d %d %d %s %d\n", suppress_start, first.get(), normal.get(),
                status(failure.status()), restored.get());
    std::printf("worker-inline %d %d %d %d %s %d %d\n", flowed.get(), direct.get(), fire.get(),
                after.get(), status(direct_failure.status()), final.get(), read());
}

void worker_notifications(bool suppress_start) {
    std::string changes;
    AsyncLocal<int> local([&](const auto& args) {
        if (!changes.empty()) {
            changes += ',';
        }
        changes += std::to_string(args.previous) + ">" + std::to_string(args.current)
                 + "/" + std::to_string(args.context_changed);
    });
    // Keep the listener and its log alive until the owner context is restored.
    ExecutionContext::capture()->run([&] {
        local.set(11);
        std::optional<TaskExecutor> pool;
        if (suppress_start) {
            const auto guard = ExecutionContext::suppress_flow();
            pool.emplace(1, 2);
        } else {
            pool.emplace(1, 2);
        }
        const auto hidden = [&] {
            const auto guard = ExecutionContext::suppress_flow();
            return pool->submit([&](const CancellationToken&) {
                const auto seen = local.get();
                local.set(22);
                return seen;
            });
        }();
        const auto normal = pool->submit([&](const CancellationToken&) {
            const auto seen = local.get();
            local.set(33);
            return seen;
        });
        pool->join();
        std::printf("worker-notify %d %s %d %d\n", suppress_start, changes.c_str(), hidden.get(), normal.get());
    });
}

void mixed_dispatch(bool on_context, bool suppressed) {
    const auto pump = std::make_shared<TaskQueue>();
    const auto sync = std::make_shared<SynchronizationContext>();
    SynchronizationContext::set_current(sync);
    const auto step = [&] { return on_context ? sync->run_one() : pump->run_one(); };
    TaskSource<int> source;
    AsyncLocal<int> local;
    int entered = 0, seen = 0;
    bool nested = false;
    local.set(11);
    const auto reenter = [&](const Task<int>&) {
        entered = local.get();
        local.set(24);
        nested = step();
        return local.get();
    };
    const auto immediate = on_context ? source.task().continue_on_current(reenter, true)
                                      : source.task().continue_with(reenter);
    local.set(35);
    const auto post = [&] {
        const auto callback = [&](const Task<int>&) {
            seen = local.get();
            local.set(36);
            return local.get();
        };
        return on_context ? source.task().continue_on_current(callback)
                          : source.task().continue_with(callback, pump);
    };
    const auto queued = [&] {
        if (suppressed) {
            const auto guard = ExecutionContext::suppress_flow();
            return post();
        }
        return post();
    }();
    local.set(46);
    CHECK(source.try_set_result(0));
    const bool remaining = step();
    std::printf("dispatch %d %d %d %d %d %d %d %d %d\n", on_context, suppressed, entered,
                nested, seen, immediate.get(), queued.get(), remaining, local.get());
}

void cancel_posted(bool on_context) {
    const auto pump = std::make_shared<TaskQueue>();
    const auto sync = std::make_shared<SynchronizationContext>();
    SynchronizationContext::set_current(sync);
    const auto step = [&] { return on_context ? sync->run_one() : pump->run_one(); };
    CancellationTokenSource cancel;
    TaskSource<int> source;
    int calls = 0;
    bool early = false;
    std::optional<Task<int>> queued;
    const auto reenter = [&](const Task<int>&) {
        cancel.cancel();
        early = queued->status() != TaskStatus::Pending;
        return step();
    };
    const auto immediate = on_context ? source.task().continue_on_current(reenter, true)
                                      : source.task().continue_with(reenter);
    const auto run = [&](const Task<int>&) { return ++calls; };
    queued = on_context ? source.task().continue_on_current(run, false, {cancel.token()})
                        : source.task().continue_with(run, pump, {cancel.token()});
    CHECK(source.try_set_result(0));
    const bool tail = step();
    std::printf("posted-cancel %d %d %d %d %d %s\n", on_context, early, immediate.get(), tail,
                calls, status(queued->status()));
}

void foreign_target() {
    using Sync = SynchronizationContext;
    const auto sync = std::make_shared<Sync>();
    const auto other = std::make_shared<Sync>();
    TaskSource<int> source;
    const auto first = source.task().continue_with([&](const Task<int>&) { return sync->run_one(); });
    Sync::set_current(sync);
    const auto second = source.task().continue_on_current(
        [&](const Task<int>&) { return Sync::current() == other; }, true);
    Sync::set_current(other);
    CHECK(source.try_set_result(0));
    const bool tail = sync->run_one();
    std::printf("posted-foreign %d %d %d\n", first.get(), tail, second.get());
}

// Native containment only. Throwing from a context transition listener is
// invalid user code and must not unwind through a worker's std::thread entry.
void worker_switch_failure() {
    const auto owner = std::this_thread::get_id();
    const auto saved = ExecutionContext::capture().value();
    for (const bool at_entry : {false, true}) {
        AsyncLocal<int> local([&](const auto& change) {
            if (change.context_changed && std::this_thread::get_id() != owner &&
                (change.current == 17) == at_entry) {
                throw std::runtime_error("worker transition");
            }
        });
        saved.run([&] {
            local.set(17);
            TaskExecutor worker(1, 2);
            CancellationTokenSource source;
            source.cancel();
            const auto skipped = worker.submit([](const CancellationToken&) { return 99; }, source.token());
            int calls = 0;
            const auto task = worker.submit([&](const CancellationToken&) {
                ++calls;
                return local.get();
            });
            try {
                worker.join();
                CHECK(false);
            } catch (const std::runtime_error& error) {
                CHECK(std::string(error.what()) == "worker transition");
            }
            worker.join();
            CHECK(matches(skipped, source.token()));
            CHECK(local.get() == 17 && calls == (at_entry ? 0 : 1));
            if (at_entry) {
                CHECK(task.status() == TaskStatus::Faulted);
                try {
                    (void)task.get();
                    CHECK(false);
                } catch (const std::runtime_error& error) {
                    CHECK(std::string(error.what()) == "worker transition");
                }
            } else {
                CHECK(task.get() == 17);
            }
        });
    }
}

void worker_context_lifetime() {
    AsyncLocal<std::shared_ptr<int>> local;
    local.set(std::make_shared<int>(19));
    const std::weak_ptr<int> captured = local.get();
    TaskExecutor worker(1, 2);
    local.clear();
    CHECK(!captured.expired());
    const auto empty = worker.submit([&](const CancellationToken&) { return local.get() == nullptr; });
    const auto ambient = [&] {
        const auto guard = ExecutionContext::suppress_flow();
        return worker.submit([&](const CancellationToken&) {
            const auto value = local.get();
            return value ? *value : 0;
        });
    }();
    worker.join();
    CHECK(empty.get() && ambient.get() == 19 && captured.expired());
}

void nested_dispatch(int count, bool capture, bool suppress) {
    using Sync = SynchronizationContext;
    AsyncLocal<int> local;
    const auto owner = std::make_shared<Sync>();
    const auto marker = std::make_shared<Sync>();
    std::vector<TaskSource<int>> chain(static_cast<std::size_t>(count) + 1);
    int sum = 0, first = 0, sync = 0, off = 0, second = 0, cleared = 0;
    for (int i = 0; i < count; ++i) {
        local.set(100 + i);
        const auto add = [&] {
            (void)chain[i].task().continue_with([&, i](const Task<int>&) {
                sum += local.get();
                local.set(200 + i);
                Sync::set_current(marker);
                if (suppress) {
                    const auto guard = ExecutionContext::suppress_flow();
                    CHECK(chain[i + 1].try_set_result(i));
                } else {
                    CHECK(chain[i + 1].try_set_result(i));
                }
                return i;
            });
        };
        if (capture) {
            add();
        } else {
            const auto guard = ExecutionContext::suppress_flow();
            add();
        }
    }

    {
        const auto guard = ExecutionContext::suppress_flow();
        (void)chain[count].task().continue_with([&](const Task<int>&) {
            first = local.get();
            sync = Sync::current() == marker;
            off = ExecutionContext::is_flow_suppressed();
            local.set(900);
            Sync::set_current(nullptr);
            return first;
        });
        (void)chain[count].task().continue_with([&](const Task<int>&) {
            second = local.get();
            cleared = !Sync::current();
            return second;
        });
    }

    local.set(999);
    Sync::set_current(owner);
    CHECK(chain[0].try_set_result(0));
    std::printf("nested-dispatch %d %d %d %d %d %d %d %d %d %d %d %d\n", count, capture, suppress,
                sum, first, sync, off, second, cleared, local.get(), Sync::current() == owner,
                ExecutionContext::is_flow_suppressed());
}

void context_lifetime() {
    AsyncLocal<std::shared_ptr<int>> reference;
    std::weak_ptr<int> lifetime;
    {
        reference.set(std::make_shared<int>(71));
        lifetime = reference.get();
        const auto captured = ExecutionContext::capture().value();
        reference.clear();
        CHECK(!lifetime.expired());
        std::thread worker([&] {
            CHECK(!reference.get());
            captured.run([&] {
                CHECK(*reference.get() == 71);
                *reference.get() = 72;
                reference.set(std::make_shared<int>(73));
            });
            CHECK(!reference.get());
        });
        worker.join();
        CHECK(!reference.get());
        CHECK(captured.run([&] { return *reference.get(); }) == 72);
    }
    CHECK(lifetime.expired());
}

}  // namespace

int main() {
    scheduling();
    composition();
    rejection_and_lifetime();
    concurrent_publication();
    long_chain();
    cancellation();
    cancellation_races();
    waiting();
    waiting_races();
    scheduled_cancellation();
    parallel_composition();
    queue_boundaries();
    concurrent_submission();
    context_flow();
    context_lifetime();
    notifications();
    notification_boundaries();
    switch_failure();
    ExecutionContext::capture()->run(synchronization);
    ExecutionContext::capture()->run(continuations);
    ExecutionContext::capture()->run(uncaptured);
    ExecutionContext::capture()->run(continuation_races);
    join_order();
    joining_races();
    for (const bool suppressed : {false, true}) {
        ExecutionContext::capture()->run([&] { worker_ambient(suppressed); });
        worker_notifications(suppressed);
        ExecutionContext::capture()->run([&] { mixed_dispatch(false, suppressed); });
        ExecutionContext::capture()->run([&] { mixed_dispatch(true, suppressed); });
    }
    ExecutionContext::capture()->run([] { cancel_posted(false); });
    ExecutionContext::capture()->run([] { cancel_posted(true); });
    ExecutionContext::capture()->run(foreign_target);
    worker_switch_failure();
    ExecutionContext::capture()->run(worker_context_lifetime);
    for (int count = 1; count <= 32; ++count) {
        for (const bool capture : {false, true}) {
            for (const bool suppress : {false, true}) {
                ExecutionContext::capture()->run([&] { nested_dispatch(count, capture, suppress); });
            }
        }
    }
    return 0;
}
