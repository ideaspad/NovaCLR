#include "vm/typed/int_read_span.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
using namespace novaclr::vm::typed;

void cases(const char* source, const IntReadSpan& span) {
    for (int32_t offset : {INT32_MIN, -1, 0, 1, 2, 3, 4, 5, INT32_MAX}) {
        for (int32_t count : {-1, 0, 1, 2, 3, 4, 5, INT32_MAX}) {
            std::printf("%s %d %d ", source, offset, count);
            try {
                const auto part = span.slice(offset, count);
                const auto length = part.view().length;
                const auto tail = part.slice(static_cast<int32_t>(length / 2));
                const auto& suffix = tail.view();
                const auto overlap = run_span(SpanOp::OverlapOffset, span.view(), suffix, {}, 0, 0);
                std::printf("%u %u %d", length, suffix.length, overlap.value ? overlap.offset : -1);
                for (uint32_t i = 0; i < suffix.length; ++i) std::printf(" %d", suffix.get(i));
                std::printf(" bad %d\n", suffix.get(suffix.length));
            } catch (const StorageError& error) {
                if (error.status != 6) std::exit(2);
                std::printf("%s%s\n", std::strcmp(error.reason, "System.IndexOutOfRangeException") == 0
                                       ? " " : "", error.reason);
            }
        }
    }
}

void change(Storage& storage, IntLists& lists, uint32_t id, const char* action, ListOp op, uint32_t arg) {
    const IntReadSpan before(storage, lists, Kind::IntList, id);
    const auto key = before.view().storage;
    const char* result = "ok";
    Call call{};
    call.owner = {Kind::IntList};
    call.id = static_cast<uint32_t>(op);
    try {
        if (op == ListOp::Trim) lists.invoke(storage, call, id, {});
        else lists.invoke(storage, call, id, {{Kind::I32, arg}});
        if (std::strcmp(action, "restore") == 0) lists.invoke(storage, call, id, {{Kind::I32, 4}});
    } catch (const StorageError& error) {
        if (error.status != 6) std::exit(2);
        result = error.reason;
    }
    storage.collect({});
    const IntReadSpan after(storage, lists, Kind::IntList, id);
    const auto same = key == after.view().storage;
    try {
        const auto slice = before.slice(0, 0);
        if (!same || slice.view().length) std::exit(3);
    } catch (const StorageError& error) {
        if (same || error.status != 6 || std::strcmp(error.reason, "System.InvalidOperationException")) {
            std::exit(4);
        }
    }
    const auto fresh = after.slice(1, 2);
    std::printf("%s %s %zu %d %d %d\n", action, result, lists.items(id).size(),
                static_cast<int>(same), fresh.view().get(0), fresh.view().get(1));
}
}  // namespace

int main() {
    using namespace novaclr::vm::typed;
    Storage storage(Plan{});
    IntLists lists;
    const auto array = storage.array(4);
    const int32_t values[] = {INT32_MIN, -7, 13, INT32_MAX};
    for (int32_t i = 0; i < 4; ++i) storage.set_element(array, i, values[i]);
    const auto list = static_cast<uint32_t>(lists.materialize({INT32_MIN, -7, 13, INT32_MAX}, true).bits);
    const auto empty = static_cast<uint32_t>(lists.materialize({}, true).bits);
    Call reserve{};
    reserve.owner = {Kind::IntList};
    reserve.id = static_cast<uint32_t>(ListOp::SetCapacity);
    for (const auto id : {list, empty}) lists.invoke(storage, reserve, id, {{Kind::I32, 8}});
    cases("array", IntReadSpan(storage, lists, Kind::Array, array));
    cases("list", IntReadSpan(storage, lists, Kind::IntList, list));
    cases("empty", IntReadSpan(storage, lists, Kind::IntList, empty));
    change(storage, lists, list, "same", ListOp::SetCapacity, 8);
    change(storage, lists, list, "reject", ListOp::SetCapacity, 3);
    change(storage, lists, list, "ensure", ListOp::EnsureCapacity, 4);
    change(storage, lists, list, "grow", ListOp::EnsureCapacity, 20);
    change(storage, lists, list, "trim", ListOp::Trim, 0);
    change(storage, lists, list, "restore", ListOp::SetCapacity, 12);
}
