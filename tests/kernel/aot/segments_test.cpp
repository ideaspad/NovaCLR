#include "aot/mixed.h"

#include <cstdint>
#include <cstdio>
#include <initializer_list>

using novaclr::aot::Action;
using novaclr::aot::Charge;
using novaclr::aot::Stop;
using Index = std::uint32_t;
using Slot = std::uint64_t;

extern "C" Action ncr_mixed_1(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_2(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_3(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_4(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_5(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_6(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_7(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_8(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_9(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_10(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_11(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_12(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_13(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_14(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_15(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_16(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_17(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_18(Slot*, Index, Index, void*, Charge) noexcept;
extern "C" Action ncr_mixed_19(Slot*, Index, Index, void*, Charge) noexcept;

namespace {

struct Ledger {
    Index remaining;
    Index steps = 0;
    Index last_index = UINT32_MAX;
    Index last_offset = UINT32_MAX;
};

bool charge(void* context, Index index, Index offset) noexcept {
    auto& state = *static_cast<Ledger*>(context);
    if (!state.remaining) return false;
    --state.remaining;
    ++state.steps;
    state.last_index = index;
    state.last_offset = offset;
    return true;
}

bool stopped(const Ledger& state, Action action, Stop expected, Index index, Index offset) {
    return action.stop == expected && action.index == index && action.il_offset == offset &&
           state.last_index == index && state.last_offset == offset && state.steps == index + 1;
}

}  // namespace

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Unexpected transfer at line %d\n", __LINE__); return 1; \
} } while (false)

int main() {
    Slot frame[]{UINT64_MAX, 0, 0};
    Ledger state{9};
    CHECK(ncr_mixed_1(frame, 3, 1, &state, charge).stop == Stop::Invalid);
    CHECK(ncr_mixed_1(frame, 2, 0, &state, charge).stop == Stop::Invalid);
    CHECK(ncr_mixed_1(frame, 3, 0, &state, nullptr).stop == Stop::Invalid);
    CHECK(state.steps == 0);
    const auto call = ncr_mixed_1(frame, 3, 0, &state, charge);
    CHECK(stopped(state, call, Stop::Call, 3, 3));
    CHECK(call.x == 1 && call.y == 21 && call.z == 1 && frame[1] == 0);
    frame[1] = 42; // Driver installs a simulated return, never re-enters the call.
    const auto store = ncr_mixed_1(frame, 3, 4, &state, charge);
    CHECK(stopped(state, store, Stop::StoreStatic, 4, 8));
    CHECK(store.y == 31 && store.x == 1 && frame[1] == 42);
    const auto load = ncr_mixed_1(frame, 3, 5, &state, charge);
    CHECK(stopped(state, load, Stop::LoadStatic, 5, 13));
    CHECK(load.y == store.y && load.x == 1);
    frame[1] = 0x80000001u;
    const auto ret = ncr_mixed_1(frame, 3, 6, &state, charge);
    CHECK(stopped(state, ret, Stop::Ret, 8, 20));
    CHECK(ret.x == 1 && frame[1] == 0xc0000000u && state.remaining == 0);

    Ledger empty{2};
    const auto zero = ncr_mixed_2(nullptr, 0, 0, &empty, charge);
    CHECK(stopped(empty, zero, Stop::Call, 0, 0) && zero.y == 22 && zero.z == 0);
    const auto done = ncr_mixed_2(nullptr, 0, 1, &empty, charge);
    CHECK(stopped(empty, done, Stop::RetVoid, 1, 5));

    Ledger exhausted{3};
    const auto failed = ncr_mixed_1(frame, 3, 0, &exhausted, charge);
    CHECK(failed.stop == Stop::Budget && failed.index == 3 && failed.il_offset == 3);
    CHECK(exhausted.steps == 3 && exhausted.last_index == 2);
    Ledger loop{41};
    const auto stopped_loop = ncr_mixed_3(nullptr, 0, 0, &loop, charge);
    CHECK(stopped_loop.stop == Stop::Budget && stopped_loop.index == 0 && loop.steps == 41);

    // Model the VM side only at explicit handoffs. Actual heap collection,
    // exception selection and reference ownership require the integration run.
    constexpr Slot high = Slot{1} << 40;
    Slot words[]{high, 0};
    Ledger identity{2};
    const auto copy = ncr_mixed_4(words, 2, 0, &identity, charge);
    CHECK(stopped(identity, copy, Stop::Managed, 0, 0) && copy.x == 0 && copy.y == 0);
    words[1] = words[0];
    const auto reference = ncr_mixed_4(words, 2, 1, &identity, charge);
    CHECK(stopped(identity, reference, Stop::Managed, 1, 1));
    CHECK(reference.x == 1 && reference.y == 1 && words[1] == high);
    Ledger branch{4};
    CHECK(ncr_mixed_5(words, 2, 0, &branch, charge).stop == Stop::Managed);
    words[1] = words[0];
    const auto nonnull = ncr_mixed_5(words, 2, 1, &branch, charge);
    CHECK(stopped(branch, nonnull, Stop::Ret, 3, 4) && words[1] == 1);

    Ledger filter{8};
    CHECK(ncr_mixed_6(words, 1, 4, &filter, charge).stop == Stop::Invalid);
    CHECK(stopped(filter, ncr_mixed_6(words, 1, 0, &filter, charge), Stop::Managed, 0, 0));
    words[0] = 0;
    CHECK(stopped(filter, ncr_mixed_6(words, 1, 1, &filter, charge), Stop::Managed, 1, 1));
    words[0] = high;
    CHECK(stopped(filter, ncr_mixed_6(words, 1, 2, &filter, charge), Stop::Managed, 4, 4));
    CHECK(words[0] == 1);
    words[0] = high;
    CHECK(stopped(filter, ncr_mixed_6(words, 1, 5, &filter, charge), Stop::Managed, 6, 7));
    CHECK(stopped(filter, ncr_mixed_6(words, 1, 7, &filter, charge), Stop::RetVoid, 7, 9));

    Ledger cleanup{3};
    CHECK(stopped(cleanup, ncr_mixed_7(nullptr, 0, 0, &cleanup, charge), Stop::Managed, 0, 0));
    CHECK(stopped(cleanup, ncr_mixed_7(nullptr, 0, 1, &cleanup, charge), Stop::Managed, 1, 2));
    CHECK(stopped(cleanup, ncr_mixed_7(nullptr, 0, 2, &cleanup, charge), Stop::RetVoid, 2, 3));
    for (const Index value : {UINT32_MAX, 0x80000000u, 0u}) {
        Ledger numeric{9};
        frame[0] = value;
        const auto number = ncr_mixed_8(frame, 3, 0, &numeric, charge);
        CHECK(stopped(numeric, number, Stop::Ret, 8, 9) && frame[1] == (value != UINT32_MAX));
    }
    for (const Index value : {UINT32_MAX, 0xfffffffeu, 0u}) {
        Ledger numeric{8};
        frame[0] = value;
        const auto number = ncr_mixed_9(frame, 3, 0, &numeric, charge);
        CHECK(stopped(numeric, number, Stop::Ret, 7, 8) && frame[1] == (value == 0xfffffffeu));
    }
    for (const Index value : {UINT32_MAX, 0x80000000u, 0x7fffffffu, 0u}) {
        const bool negative = value > INT32_MAX;
        frame[0] = value;
        Ledger compare{6};
        const auto gt = ncr_mixed_10(frame, 3, 0, &compare, charge);
        CHECK(stopped(compare, gt, Stop::Ret, 5, 6) && frame[1] == static_cast<Slot>(negative));
        Ledger jump{7};
        const auto bgt = ncr_mixed_11(frame, 3, 0, &jump, charge);
        CHECK(bgt.stop == Stop::Ret && jump.steps == 7 && bgt.il_offset == (negative ? 9u : 7u));
        CHECK(frame[1] == static_cast<Slot>(negative));
    }
    for (const Index gate : {2u, 4u, 6u}) {
        Ledger choose{4};
        CHECK(stopped(choose, ncr_mixed_12(frame, 2, 0, &choose, charge), Stop::Managed, 1, 1));
        CHECK(ncr_mixed_12(frame, 2, gate + 1, &choose, charge).stop == Stop::Invalid);
        const auto value = ncr_mixed_12(frame, 2, gate, &choose, charge);
        CHECK(value.stop == Stop::Ret && frame[1] == (gate - 2) / 2 && choose.steps == 4);
    }
    Ledger selected{4};
    CHECK(ncr_mixed_13(frame, 2, 2, &selected, charge).il_offset == 23 && frame[1] == 2);
    CHECK(ncr_mixed_14(frame, 2, 2, &selected, charge).il_offset == 19 && frame[1] == 0);
    for (const Slot value : {Slot{0}, Slot{64}, UINT64_MAX}) {
        Ledger wide{10};
        frame[0] = value;
        CHECK(ncr_mixed_15(frame, 3, 0, &wide, charge).stop == Stop::Managed);
        frame[1] = value;
        const auto rem = ncr_mixed_15(frame, 3, 1, &wide, charge);
        CHECK(stopped(wide, rem, Stop::Managed, 7, 8) && rem.x == 1 && rem.z == 2);
        CHECK(frame[1] == (value >> 6) - 1 && frame[2] == 64);
        frame[1] %= frame[2];
        const auto done15 = ncr_mixed_15(frame, 3, 8, &wide, charge);
        CHECK(stopped(wide, done15, Stop::Ret, 9, 10) && frame[1] == ((value >> 6) - 1) % 64);
        Ledger shifts{8};
        CHECK(ncr_mixed_16(frame, 3, 0, &shifts, charge).stop == Stop::Ret);
        CHECK(frame[1] == (value == UINT64_MAX ? UINT32_MAX : 0u));
    }
    {
        constexpr Slot mask = UINT64_C(0x1122334455667788);
        Slot wide64[]{UINT64_C(0xfedcba9876543210), 0, 0};
        Ledger ledger{4};
        const auto copy64 = ncr_mixed_17(wide64, 3, 0, &ledger, charge);
        CHECK(stopped(ledger, copy64, Stop::Managed, 0, 0));
        wide64[1] = wide64[0];
        const auto done64 = ncr_mixed_17(wide64, 3, 1, &ledger, charge);
        CHECK(stopped(ledger, done64, Stop::Managed, 3, 11) && done64.x == 1 &&
              wide64[1] == (wide64[0] ^ mask) && ledger.steps == 4);
    }
    {
        constexpr Slot snan = UINT64_C(0x7ff0000000000001);
        Slot fp[]{snan, 0, 0};
        Ledger ledger{4};
        const auto done_fp = ncr_mixed_18(fp, 3, 0, &ledger, charge);
        CHECK(stopped(ledger, done_fp, Stop::Managed, 3, 3) && done_fp.x == 1 &&
              fp[1] == snan && ledger.steps == 4);
    }
    {
        struct Case { Slot base, delta, expected; };
        constexpr Case cases[] = {
            {0, UINT32_MAX, UINT64_MAX},
            {0x80000000ull, 0x80000000u, 0},
            {10, UINT64_C(0xdeadbeef00000005), 15},
            {10, UINT64_C(0xdeadbeefffffffff), 9}
        };
        for (const auto& item : cases) {
            Slot add_frame[]{item.base, item.delta, 0, 0};
            Ledger ledger{4};
            const auto copy_base = ncr_mixed_19(add_frame, 4, 0, &ledger, charge);
            CHECK(stopped(ledger, copy_base, Stop::Managed, 0, 0));
            add_frame[2] = add_frame[0];
            const auto done19 = ncr_mixed_19(add_frame, 4, 1, &ledger, charge);
            CHECK(stopped(ledger, done19, Stop::Managed, 3, 3) && done19.x == 2 &&
                  add_frame[2] == item.expected && ledger.steps == 4);
        }
    }
    std::puts("AOT segment transfers passed");
    return 0;
}
