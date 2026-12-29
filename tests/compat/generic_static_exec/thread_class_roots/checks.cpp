#include "bcl/net10/corelib.h"
#include "metadata/image.h"
#include "novaclr.h"
#include "vm/managed_calls.h"
#include "vm/typed/instance_imports.h"
#include "vm/typed/module_index.h"

#include <array>
#include <cstdint>
#include <exception>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm;

struct Row {
    unsigned guest;
    std::string method;
    int32_t input;
    int32_t status;
    int32_t expected;
};

using Trace = std::array<std::vector<Row>, 6>;

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<class F>
void run_worker(F action) {
    std::packaged_task<void()> task(std::move(action));
    auto done = task.get_future();
    std::thread thread(std::move(task));
    thread.join();
    done.get();
}

metadata::Image load(const char* path) {
    std::ifstream input(path, std::ios::binary);
    check(input.good(), path);
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    return metadata::parse_image(bytes.data(), bytes.size());
}

Trace read_trace(const char* path) {
    Trace trace;
    std::ifstream input(path);
    check(input.good(), path);
    unsigned phase = 0;
    Row row{};
    while (input >> phase >> row.guest >> row.method >> row.input >> row.status >> row.expected) {
        check(phase < trace.size() && row.guest < 2 && row.status == 0, "invalid trace row");
        trace[phase].push_back(row);
    }
    check(input.eof(), "corrupt trace");
    for (unsigned p = 0; p < trace.size(); ++p) check(!trace[p].empty(), "empty trace phase");
    return trace;
}

const char* owner_name(unsigned guest) { return guest ? "Guest" : "Shared.Home"; }

const metadata::Method& find_method(const metadata::Image& image, const char* type, const char* name) {
    const metadata::Method* result = nullptr;
    check(!metadata::resolve_method(image, type, name, "i32(i32)", result), name);
    return *result;
}

template<class Action>
void expect_error(Action action, int status, std::string_view reason) {
    try {
        action();
    } catch (const ir::Error& error) {
        if (error.status == status && error.reason == reason) return;
        std::cerr << "unexpected ir::Error status=" << error.status << " reason=" << error.reason
                  << " expected=" << status << " " << reason << '\n';
        throw;
    } catch (const metadata::ParseError& error) {
        if (error.status == status && error.reason == reason) return;
        std::cerr << "unexpected metadata::ParseError status=" << error.status << " reason=" << error.reason
                  << " expected=" << status << " " << reason << '\n';
        throw;
    }
    throw std::runtime_error(std::string("missing expected error: ") + std::string(reason));
}

std::vector<uint8_t> corrupt_thread_static_ctor(const metadata::Image& image) {
    const typed::Module module(image);
    const auto& tables = module.tables;
    auto bytes = image.bytes;
    bool mutated = false;
    check(tables.count(10) >= 2, "expected multiple MemberRefs");
    const size_t sig_width = tables.offset(10, 2, 0) - tables.offset(10, 1, 2);
    check(sig_width == 2 || sig_width == 4, "unexpected MemberRef signature width");
    for (uint32_t i = 1; i <= tables.count(12); ++i) {
        const auto target = tables.get(12, i, 0);
        if ((target & 31u) != 1u) continue;
        const auto ctor = tables.get(12, i, 1);
        if ((ctor & 7u) != 3u) continue;
        const auto member = ctor >> 3;
        const auto parent = tables.get(10, member, 0);
        if ((parent & 7u) != 1u || !bcl::net10::is_runtime_ref(tables, parent >> 3,
            image.bytes, "System", "ThreadStaticAttribute")) continue;
        const auto cur_sig = tables.get(10, member, 2);
        uint32_t other = 0;
        for (uint32_t row = 1; row <= tables.count(10); ++row) {
            if (tables.get(10, row, 2) != cur_sig) { other = row; break; }
        }
        check(other != 0, "missing distinct MemberRef signature");
        const auto dst = tables.offset(10, member, 2);
        const auto src = tables.offset(10, other, 2);
        for (size_t b = 0; b < sig_width; ++b) bytes.at(dst + b) = bytes.at(src + b);
        mutated = true;
        break;
    }
    check(mutated, "missing ThreadStaticAttribute custom attribute");
    return bytes;
}

void public_abi_run(const metadata::Image& store, const metadata::Image& client, const Trace& trace, unsigned first) {
    uint64_t context = 0;
    check(!novaclr_create(NOVACLR_ABI_V1, &context) && context, "novaclr_create");
    try {
        const metadata::Image* files[] = {&store, &client};
        uint64_t images[2]{};
        for (auto i : {first, first ^ 1u}) {
            const auto& data = files[i]->bytes;
            check(!novaclr_load(context, data.data(), static_cast<uint32_t>(data.size()), &images[i]), "novaclr_load");
        }
        const auto invoke = [&](const Row& row) {
            uint64_t method = 0;
            check(!novaclr_resolve(context, images[row.guest], owner_name(row.guest), row.method.c_str(),
                                   "i32(i32)", &method), row.method.c_str());
            constexpr int32_t sentinel = 0x2468a;
            int32_t output = sentinel;
            const auto status = novaclr_invoke_i32(context, method, &row.input, 1, &output);
            if (status != row.status || output != row.expected) {
                std::cerr << "public_abi mismatch " << row.method << " status=" << status
                          << " got=" << output << " expected=" << row.expected << '\n';
                throw std::runtime_error("public_abi_run mismatch");
            }
        };
        // Verify wrong-thread ABI call returns status 8 without mutating output.
        uint64_t ping = 0;
        check(!novaclr_resolve(context, images[1], "Guest", "ReadFrozen", "i32(i32)", &ping), "resolve ReadFrozen");
        run_worker([&] {
            constexpr int32_t sentinel = 0x13579;
            int32_t arg = 0, out = sentinel;
            check(novaclr_invoke_i32(context, ping, &arg, 1, &out) == 8 && out == sentinel,
                  "wrong-thread ABI call did not return 8");
        });
        for (const auto& row : trace[1]) invoke(row);
    } catch (...) {
        (void)novaclr_destroy(context);
        throw;
    }
    check(!novaclr_destroy(context), "novaclr_destroy");
}

struct CrossSession {
    const metadata::Image& store;
    const metadata::Image& client;
    typed::ModuleIndex modules[2]{};
    typed::StaticState states[2]{};

    typed::Plan plan(unsigned guest, const char* name) {
        const auto& file = guest ? client : store;
        return modules[guest].compile(file, find_method(file, owner_name(guest), name), {&store, &client});
    }

    int32_t invoke(unsigned guest, const char* name, int32_t input = 0) {
        const auto body = plan(guest, name);
        const typed::StaticImages images{body.dependencies.get(), {{&store, &states[0]}, {&client, &states[1]}}};
        return typed::execute_with_images(body, &input, 1, 100000, 64, states[guest], images);
    }
};

void internal_cross_image(const metadata::Image& store, const metadata::Image& client, const Trace& trace) {
    CrossSession session{store, client};
    const auto replay = [&](unsigned phase) {
        for (const auto& row : trace[phase]) {
            const auto actual = session.invoke(row.guest, row.method.c_str(), row.input);
            if (actual != row.expected) {
                std::cerr << "phase=" << phase << " " << owner_name(row.guest) << "::" << row.method
                          << "(" << row.input << ") got=" << actual << " expected=" << row.expected << '\n';
                throw std::runtime_error("cross-image replay mismatch");
            }
        }
    };

    // Phase 0: Worker 0 writes ThreadStatic string & exits.
    run_worker([&] { replay(0); });
    // Phase 1: Main thread reclaims Worker 0, installs shared Gauge into recycled slot ID,
    // verifies peer GC preserves it, and sets up main-thread ThreadStatic class slots & cctors.
    replay(1);
    const size_t main_keys = session.states[0].closed_keys.size();
    check(main_keys >= 6, "expected main-thread closed_keys");

    // Phase 2..4: Outer worker -> nested inner worker -> unwind -> outer worker exits.
    run_worker([&] {
        replay(2);
        run_worker([&] { replay(3); });
        replay(4);
    });

    // Phase 5: First row is Guest.WorkerAlive() BEFORE any Store method runs reclaim!
    // Must immediately return 0 (dead worker's Gauge root is NOT retained by peer GC).
    replay(5);
    // After Store reclaims dead Worker 1 and Worker 2 slots, closed_keys must equal main_keys
    // (only Main thread's keys + shared keys remain; zero leaked worker slot keys).
    const size_t after_keys = session.states[0].closed_keys.size();
    if (after_keys != main_keys) {
        std::cerr << "closed_keys leaked: before=" << main_keys << " after=" << after_keys << '\n';
        throw std::runtime_error("worker closed_keys not reclaimed");
    }

    // Context teardown: both ImageHeaps must expire cleanly (no cyclic retention).
    std::weak_ptr<typed::ImageHeap> store_heap = session.states[0].heap;
    std::weak_ptr<typed::ImageHeap> client_heap = session.states[1].heap;
    session.states[0] = {};
    session.states[1] = {};
    check(store_heap.expired() && client_heap.expired(), "ImageHeap retained after teardown");
}

void invalid_cross_image(const metadata::Image& store, const metadata::Image& client) {
    // 1. Tampered ThreadStaticAttribute .ctor in Store.dll -> status 3 at bind time.
    {
        const auto bad_bytes = corrupt_thread_static_ctor(store);
        const auto bad_store = metadata::parse_image(bad_bytes.data(), bad_bytes.size());
        typed::ModuleIndex idx;
        expect_error([&] {
            (void)idx.compile(client, find_method(client, "Guest", "InstallLocals"), {&bad_store, &client});
        }, 3, "invalid ThreadStatic constructor");
    }

    // 2. Mutated IL stsfld to readonly [ThreadStatic] Box<int>.Frozen -> status 3.
    {
        const auto& reject_store = find_method(client, "Guest", "RejectStore");
        const auto& read_frozen = find_method(client, "Guest", "ReadFrozen");
        check(client.bytes.at(reject_store.il_offset) == 0x14 &&
              client.bytes.at(reject_store.il_offset + 1) == 0x80 &&
              client.bytes.at(read_frozen.il_offset) == 0x7e,
              "unexpected RejectStore/ReadFrozen IL");
        auto bytes = client.bytes;
        for (size_t i = 1; i <= 4; ++i)
            bytes.at(reject_store.il_offset + 1 + i) = client.bytes.at(read_frozen.il_offset + i);
        const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
        typed::ModuleIndex idx;
        expect_error([&] {
            (void)idx.compile(corrupt, find_method(corrupt, "Guest", "RejectStore"), {&store, &corrupt});
        }, 3, "store to readonly field");
    }

    // 3. Forged plan verifier + runtime binding checks + clean recovery in same session.
    {
        typed::ModuleIndex index;
        const auto& entry = find_method(client, "Guest", "RejectStore");
        auto plan = index.compile(client, entry, {&store, &client});
        const typed::Module module(client);
        const typed::InstanceImports projected(module, *plan.dependencies);
        const auto verify = [&] { typed::verify(projected.module(), plan, plan.methods.at(plan.entry)); };
        check(plan.reference_statics, "missing reference_statics on thread class plan");
        plan.reference_statics = false;
        expect_error(verify, 3, "invalid imported static field access");
        plan.reference_statics = true;

        typed::Field* target_field = nullptr;
        for (auto& item : plan.fields) {
            if (item.second.is_static) { target_field = &item.second; break; }
        }
        check(target_field != nullptr, "missing static field");
        const auto saved = *target_field;
        target_field->storage_element = 8;
        expect_error(verify, 3, "closed static field disagrees with source IL");
        *target_field = saved;
        target_field->type = {typed::Kind::I32};
        expect_error(verify, 3, "closed static field disagrees with source IL");
        *target_field = saved;
        verify();

        typed::ModuleIndex other;
        const auto stale = other.managed({&store, &client});
        typed::StaticState caller, target;
        typed::StaticImages images{stale.get(), {{&store, &target}}};
        const int32_t x = 9;
        const auto run = [&] { return typed::execute_with_images(plan, &x, 1, 10000, 32, caller, images); };
        expect_error(run, 3, "stale imported static owner");
        images.generation = plan.dependencies.get();
        images.states.at(&store) = &caller;
        expect_error(run, 3, "unbound imported static storage");
        check(!target.heap && !caller.heap && target.closed_keys.empty() && caller.closed_keys.empty(),
              "premature publication after rejected binding");
        images.states.at(&store) = &target;
        check(run() == 9 && target.heap && caller.heap && target.closed_keys.size() == 1,
              "recovery after rejected binding failed");
    }
}

void local_plain_checks(const metadata::Image& local) {
    const auto compile_local = [&](const char* type, const char* name) {
        return typed::compile(local, find_method(local, type, name));
    };

    // 1. Controlled refusals: Erased struct & untyped [ThreadStatic] object.
    expect_error([&] { (void)compile_local("RefusedSlots", "RejectErasedStruct"); },
                 5, "unsupported static value layout");
    expect_error([&] { (void)compile_local("RefusedSlots", "RejectUntypedObject"); },
                 5, "unsupported thread static reference");

    // 2. Tampered ThreadStaticAttribute .ctor rejected even on a struct-only method!
    {
        const auto bad_bytes = corrupt_thread_static_ctor(local);
        const auto bad_local = metadata::parse_image(bad_bytes.data(), bad_bytes.size());
        expect_error([&] {
            (void)typed::compile(bad_local, find_method(bad_local, "LocalCases", "ReadOnlyPacket"));
        }, 3, "invalid ThreadStatic constructor");
    }

    // 3. Mutated IL stsfld to readonly FrozenPacket and FrozenHolder -> status 3.
    {
        const auto patch_store = [&](const char* store_fn, const char* read_fn) {
            const auto sp = compile_local("LocalCases", store_fn);
            const auto rp = compile_local("LocalCases", read_fn);
            uint32_t store_il = UINT32_MAX, read_il = UINT32_MAX;
            for (const auto& ins : sp.methods.at(sp.entry).code)
                if (ins.op == 0x80) { store_il = ins.il; break; }
            for (const auto& ins : rp.methods.at(rp.entry).code)
                if (ins.op == 0x7e) { read_il = ins.il; break; }
            const auto& s = find_method(local, "LocalCases", store_fn);
            const auto& r = find_method(local, "LocalCases", read_fn);
            check(store_il != UINT32_MAX && read_il != UINT32_MAX &&
                  local.bytes.at(s.il_offset + store_il) == 0x80 &&
                  local.bytes.at(r.il_offset + read_il) == 0x7e, "missing stsfld/ldsfld");
            auto bytes = local.bytes;
            for (size_t i = 1; i <= 4; ++i)
                bytes.at(s.il_offset + store_il + i) = local.bytes.at(r.il_offset + read_il + i);
            const auto corrupt = metadata::parse_image(bytes.data(), bytes.size());
            expect_error([&] {
                (void)typed::compile(corrupt, find_method(corrupt, "LocalCases", store_fn));
            }, 3, "store to readonly field");
        };
        patch_store("RejectStructStore", "ReadFrozenPacket");
        patch_store("RejectHolderStore", "ReadFrozenHolder");
    }

    // 4. Forged plan verifier check on non-generic static struct field.
    {
        auto plan = compile_local("LocalCases", "ReadOnlyPacket");
        const typed::Module module(local);
        check(plan.reference_statics, "missing reference_statics on local static struct");
        plan.reference_statics = false;
        expect_error([&] { typed::verify(module, plan, plan.methods.at(plan.entry)); },
                     3, "missing static value image state");
        plan.reference_statics = true;
        typed::verify(module, plan, plan.methods.at(plan.entry));
    }

    // 5. Multi-thread isolation, nested workers, GC live bytes & slot reclamation on non-generic [ThreadStatic] slots.
    {
        const auto p_init = compile_local("LocalCases", "InitAndRead");
        const auto p_snap = compile_local("LocalCases", "ThreadSnapshot");
        const auto p_write = compile_local("LocalCases", "ThreadWriteAll");
        const auto p_clear = compile_local("LocalCases", "ClearAll");
        const auto p_live = compile_local("LocalCases", "LiveBytes");

        typed::StaticState state;
        const auto call = [&](const typed::Plan& plan, int32_t x = 0) {
            return typed::execute(plan, &x, 1, 100000, 64, &state);
        };
        const auto base_live = call(p_live);
        const auto main_init = call(p_init, 0);
        const auto post_init_live = call(p_live);
        check(post_init_live > base_live, "expected non-zero live bytes after PlainSlots init");
        const size_t main_keys = state.closed_keys.size();
        check(main_keys >= 7, "expected main-thread non-generic ThreadStatic slot keys");

        // SharedPacket score for ticket=1 -> v=6: 6*10000 + 6*1000 + 7*100 + 8*10 + 2 = 66782
        // Expected empty-thread ThreadSnapshot = sp * 10 + Starts = 66782 * 10 + 1 = 667821.
        constexpr int32_t expected_empty_worker = 667821;
        run_worker([&] {
            check(call(p_snap) == expected_empty_worker, "worker 1 did not observe isolated default ThreadStatic slots");
            const auto w1_val = call(p_write, 4);
            check(w1_val > 0, "worker 1 write failed");
            const auto w1_live = call(p_live);
            check(w1_live > post_init_live, "worker 1 roots not tracked by GC");
            run_worker([&] {
                check(call(p_snap) == expected_empty_worker, "worker 2 did not observe isolated default ThreadStatic slots");
                check(call(p_write, 6) > 0, "worker 2 write failed");
            });
            // Worker 1's own slots must remain untouched after Worker 2 exits.
            check(call(p_live) == w1_live, "worker 2 exit corrupted worker 1 live roots");
        });

        // After Worker 1 and Worker 2 both exit, live bytes and closed_keys must return to Main thread baseline!
        const auto after_workers_live = call(p_live);
        if (after_workers_live != post_init_live) {
            std::cerr << "local plain live bytes leaked: post_init=" << post_init_live
                      << " after_workers=" << after_workers_live << '\n';
            throw std::runtime_error("worker local non-generic ThreadStatic roots leaked");
        }
        check(state.closed_keys.size() == main_keys, "worker local closed_keys not reclaimed");
        check(call(p_init, 0) == main_init, "main thread slots corrupted after workers exited");

        // Clear all writable slots and tear down state.
        call(p_clear, 0);
        std::weak_ptr<typed::ImageHeap> local_heap = state.heap;
        state = {};
        check(local_heap.expired(), "local ImageHeap retained after teardown");
    }
}

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 5) return 2;
    const auto store = load(argv[1]);
    const auto client = load(argv[2]);
    const auto trace = read_trace(argv[3]);
    const auto local = load(argv[4]);

    public_abi_run(store, client, trace, 0);
    public_abi_run(store, client, trace, 1);
    internal_cross_image(store, client, trace);
    invalid_cross_image(store, client);
    local_plain_checks(local);

    std::cout << "ThreadClassRoots contexts=2 phases=6 recycled=1 peer_gc=1 invalid=8 local_plain=1\n";
} catch (const novaclr::ir::Error& error) {
    std::cerr << "status=" << error.status << " IL=" << error.il_offset << " " << error.reason << '\n';
    return 1;
} catch (const novaclr::metadata::ParseError& error) {
    std::cerr << "metadata=" << error.status << " " << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
