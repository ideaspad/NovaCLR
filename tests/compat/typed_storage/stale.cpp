#include "vm/typed/storage.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace {
using namespace novaclr::vm::typed;

constexpr uint32_t type_token = 0x02000002;
constexpr uint32_t method_token = 0x06000001;
constexpr int batches = 128;

#define CHECK(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "typed storage stale line %d: %s\n", __LINE__, #expression); \
    std::exit(EXIT_FAILURE); \
} } while (false)

template<class Action>
void reject(int status, Action action, const char* reason = nullptr) {
    try {
        action();
    } catch (const StorageError& error) {
        CHECK(error.status == status && error.reason);
        CHECK(!reason || std::strcmp(reason, error.reason) == 0);
        return;
    }
    CHECK(false);
}

void check_dead(Storage& store, uint32_t id) {
    reject(3, [&] { (void)store.type(id); });
    reject(3, [&] { store.control_finalizer(id, false); });
    reject(3, [&] { store.control_finalizer(id, true); });
}

void check_object_arrays() {
    Plan plan;
    plan.classes[type_token].base = 0x01000001;
    plan.classes[type_token].instance_supported = true;
    plan.finalizers[type_token] = method_token;
    Storage store(plan);
    const auto root = store.object_array(4);
    CHECK(store.length(root) == 4 && store.is_object_array(root) && !store.is_array(root));
    for (int i = 0; i < 4; ++i) {
        CHECK(store.object_element(root, i).kind == Kind::Null);
    }
    reject(6, [&] { store.object_array(-1); }, "System.OverflowException");
    reject(7, [&] { store.object_array(INT32_MAX); });
    reject(6, [&] { store.object_element(0, 0); }, "System.NullReferenceException");
    reject(6, [&] { store.object_element(root, -1); }, "System.IndexOutOfRangeException");
    reject(6, [&] { store.set_object_element(root, 4, {0, Kind::Null}); },
           "System.IndexOutOfRangeException");
    reject(3, [&] { store.element(root, 0); });
    reject(3, [&] { store.clear(root); });
    reject(3, [&] { store.copy(root, 0, root, 0, 0); });
    reject(6, [&] { store.collect({root}, -1); }, "System.ArgumentOutOfRangeException");
    reject(6, [&] { store.generation(0); }, "System.ArgumentNullException");
    reject(6, [&] { store.collection_count(-1); }, "System.ArgumentOutOfRangeException");
    CHECK(store.collection_count(INT32_MAX) == 0);
    store.collect({root}, 0);
    store.collect({root}, 1);
    CHECK(store.generation(root) == 2);

    for (int i = 0; i < 256; ++i) {
        const auto item = store.object(type_token);
        const auto box = store.box(i);
        const auto array = store.array(1);
        store.set_element(array, 0, ~i);
        store.set_object_element(root, 0, {item, Kind::Object});
        store.set_object_element(root, 1, {item, Kind::Object});
        store.set_object_element(root, 2, {box, Kind::Object});
        store.set_object_element(root, 3, {array, Kind::Array});
        reject(3, [&] { store.object_element(array, 0); });
        reject(5, [&] { store.set_object_element(root, 0, {item, Kind::Exception}); });
        reject(5, [&] { store.set_object_element(root, 0, {0, Kind::I32}); });
        reject(3, [&] { store.set_object_element(root, 0, {root, Kind::Object}); });
        reject(3, [&] { store.set_object_element(root, 0, {item, Kind::Array}); });
        CHECK(store.object_element(root, 0).bits == item);
        const auto low = store.collection_count(0);
        const auto high = store.collection_count(1);
        store.collect({root}, 0);
        CHECK(store.generation(box) == 1 && store.generation(array) == 1);
        CHECK(store.collection_count(0) == low + 1 && store.collection_count(1) == high);
        store.collect({root}, 1);
        CHECK(store.generation(box) == 2 && store.generation(array) == 2);
        CHECK(store.collection_count(0) == low + 2 && store.collection_count(1) == high + 1);
        CHECK(store.unbox(store.object_element(root, 2).bits) == i);
        CHECK(store.object_element(root, 3).kind == Kind::Array);
        CHECK(store.element(store.object_element(root, 3).bits, 0) == ~i);
        CHECK(!store.next_finalizer().object());

        // Supply an opaque string ID numerically identical to a managed ID.
        // The first replacement must drop exactly one of the two real edges.
        store.set_object_element(root, 0, {item, Kind::String});
        store.collect({root});
        CHECK(store.object_element(root, 0).kind == Kind::String);
        CHECK(store.object_element(root, 0).bits == item);
        CHECK(!store.next_finalizer().object());
        store.set_object_element(root, 1, {0, Kind::Null});
        store.collect({root});
        {
            auto job = store.next_finalizer();
            CHECK(job.object() == item && job.method() == method_token);
            store.collect({root});
            CHECK(store.type(item) == type_token);
        }
        store.collect({root});
        check_dead(store, item);
        reject(3, [&] { store.set_object_element(root, 0, {item, Kind::Object}); });
        CHECK(store.object_element(root, 0).kind == Kind::String);
    }
    store.collect({});
    CHECK(!store.is_object_array(root));
    reject(3, [&] { store.object_element(root, 0); });
}

void run() {
    Plan plan;
    plan.classes[type_token].base = 0x01000001;
    plan.classes[type_token].instance_supported = true;
    plan.finalizers[type_token] = method_token;
    Storage store(plan);
    const auto root = store.object(type_token);
    std::set<uint32_t> issued{root};
    for (int i = 0; i < batches; ++i) {
        const auto ordinary = store.object(0);
        const auto array = store.array(5);
        const auto box = store.box(i);
        const auto suppressed = store.object(type_token);
        const auto pending = store.object(type_token);
        for (const auto id : {ordinary, array, box, suppressed, pending}) {
            CHECK(issued.insert(id).second);
        }
        store.control_finalizer(suppressed, true);
        store.collect({root});
        for (const auto id : {ordinary, array, box, suppressed}) {
            check_dead(store, id);
        }

        // The queue and the running scope each keep their own reference.
        // Neither collection is given the pending object as a stack root.
        store.collect({root});
        CHECK(store.type(pending) == type_token);
        {
            auto job = store.next_finalizer();
            CHECK(job.object() == pending && job.method() == method_token);
            store.collect({root});
            CHECK(store.type(pending) == type_token);
            CHECK(!store.next_finalizer().object());
        }
        store.collect({root});
        check_dead(store, pending);
        CHECK(!store.next_finalizer().object());
        CHECK(store.type(root) == type_token);
    }
    reject(6, [&] { store.control_finalizer(0, false); }, "System.ArgumentNullException");
    reject(6, [&] { store.control_finalizer(0, true); }, "System.ArgumentNullException");
    store.collect({});
    {
        auto job = store.next_finalizer();
        CHECK(job.object() == root && job.method() == method_token);
    }
    store.collect({});
    check_dead(store, root);
    CHECK(!store.next_finalizer().object());
    std::printf("typed storage stale OK batches=%d distinct_ids=%zu\n", batches, issued.size());
}

}  // namespace

int main() {
    check_object_arrays();
    run();
    return EXIT_SUCCESS;
}
