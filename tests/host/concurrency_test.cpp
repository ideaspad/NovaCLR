#include "novaclr.h"
#include "context.h"

#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>

namespace {

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s failed at line %d: %s\n", __func__, __LINE__, #expr); \
        return false; \
    } \
} while (0)

bool read_failure(std::string& message) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed > 1);
    message.assign(needed, 'x');
    uint32_t written = 0;
    CHECK(novaclr_diagnostic(message.data(), needed, &written) == 0);
    CHECK(written == needed && message.find('\0') == needed - 1);
    return true;
}

bool check_non_owner(uint64_t handle, std::string& failure) {
    uint32_t needed = 0;
    CHECK(novaclr_diagnostic(nullptr, 0, &needed) == 0 && needed == 1);
    CHECK(novaclr_destroy(0) == 2);
    std::string invalid_handle;
    CHECK(read_failure(invalid_handle));
    CHECK(novaclr_destroy(handle) == 8);
    CHECK(read_failure(failure) && failure != invalid_handle);
    return true;
}

// H06: the owner has a different failure on record before the worker starts.
bool test_wrong_thread_preserves_owner_and_diagnostic() {
    uint64_t handle = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &handle) == 0);
    uint64_t other = UINT64_MAX;
    CHECK(novaclr_create(0, &other) == 1 && other == UINT64_MAX);
    std::string before;
    CHECK(read_failure(before));

    bool worker_ok = false;
    std::string worker_failure;
    std::thread worker([&] { worker_ok = check_non_owner(handle, worker_failure); });
    worker.join();
    CHECK(worker_ok && worker_failure != before);
    std::string after;
    CHECK(read_failure(after) && after == before);
    CHECK(novaclr_destroy(handle) == 0);
    CHECK(novaclr_destroy(handle) == 2);
    return true;
}

// H06: rejecting a nested scope must not release the outer execution.
bool test_executing_context_rejects_reentry_and_destroy() {
    uint64_t handle = 0;
    CHECK(novaclr_create(NOVACLR_ABI_V1, &handle) == 0);
    {
        novaclr::host::ExecutionScope outer(handle);
        CHECK(outer.status() == 0);
        {
            novaclr::host::ExecutionScope nested(handle);
            CHECK(nested.status() == 8);
        }
        CHECK(novaclr_destroy(handle) == 8);
        novaclr::host::ExecutionScope retry(handle);
        CHECK(retry.status() == 8);
    }
    CHECK(novaclr_destroy(handle) == 0);
    return true;
}

// Each gate is used once by exactly two threads.
class PairGate {
public:
    void arrive_and_wait() {
        std::unique_lock<std::mutex> lock(mutex_);
        if (++arrivals_ == 2) {
            ready_.notify_one();
        } else {
            ready_.wait(lock, [this] { return arrivals_ == 2; });
        }
    }

private:
    std::mutex mutex_;
    std::condition_variable ready_;
    int arrivals_ = 0;
};

struct Attempt {
    uint64_t handle = UINT64_MAX;
    int32_t create_status = -1;
    int32_t destroy_status = -1;
};

// H07: keep the winner alive until both calls have returned.
bool test_simultaneous_create_has_one_owner() {
    PairGate start;
    PairGate finished;
    const auto compete = [&](Attempt& attempt) {
        start.arrive_and_wait();
        attempt.create_status = novaclr_create(NOVACLR_ABI_V1, &attempt.handle);
        finished.arrive_and_wait();
        if (attempt.create_status == 0) {
            attempt.destroy_status = novaclr_destroy(attempt.handle);
        }
    };
    Attempt first;
    Attempt second;
    std::thread worker([&] { compete(first); });
    compete(second);
    worker.join();

    const Attempt& winner = first.create_status == 0 ? first : second;
    const Attempt& loser = first.create_status == 0 ? second : first;
    CHECK(winner.create_status == 0 && winner.handle != 0);
    CHECK(loser.create_status == 8 && loser.handle == UINT64_MAX);
    CHECK(winner.destroy_status == 0);
    return true;
}

}  // namespace

int main() {
    if (!test_wrong_thread_preserves_owner_and_diagnostic() ||
        !test_executing_context_rejects_reentry_and_destroy() ||
        !test_simultaneous_create_has_one_owner()) {
        return 1;
    }
    std::puts("TASK-002 H06-H07 OK");
    return 0;
}
