#ifndef NOVACLR_VM_TYPED_MEMORY_STATISTICS_H
#define NOVACLR_VM_TYPED_MEMORY_STATISTICS_H

#include "vm/typed/bind_extension.h"

namespace novaclr::vm::typed {

enum class MemoryStatOp : uint8_t {
    Snapshot, Index, Generation, Size, Fragmented, Committed, Available, Promoted,
    Pinned, Pending, Concurrent, Compacted, Percent, Generations, Pauses, Length,
    Empty, Item, SizeBefore, SizeAfter, FragmentationBefore, FragmentationAfter,
};

inline bool report_span(Shape& shape, std::string_view element) {
    return shape.take({0x15, 0x11}) && shape.runtime("ReadOnlySpan`1") &&
           shape.take({1, 0x11}) && shape.runtime(element) && shape.end();
}

inline bool bind_memory_statistics(const BindingRequest& request, Call& result) {
    if (request.instantiated) return false;
    using Op = MemoryStatOp;
    const Type report{Kind::MemoryReport}, i32{Kind::I32};
    const auto name = request.name;
    auto sig = request.shape;
    auto bind = [&](Op op, Type owner, Type output, std::vector<Type> args = {}) {
        result = {{output, std::move(args), owner != Type{}}, owner, request.token,
                  Builtin::MemoryStatistics, static_cast<uint32_t>(op)};
        return true;
    };
    if (name == "GetGCMemoryInfo" && request.runtime_owner("GC")) {
        if (sig.take({0, 0, 0x11}) && sig.runtime("GCMemoryInfo") && sig.end())
            return bind(Op::Snapshot, {}, report);
        if (sig.take({0, 1, 0x11}) && sig.runtime("GCMemoryInfo") && sig.take({0x11}) &&
            sig.runtime("GCKind") && sig.end())
            return bind(Op::Snapshot, {}, report, {i32});
        return false;
    }
    if (name.substr(0, 4) != "get_") return false;
    if (request.runtime_owner("GCMemoryInfo")) {
        if (name == "get_Generation" && sig.end({0x20, 0, 8})) return bind(Op::Generation, report, i32);
        if (name == "get_Compacted" && sig.end({0x20, 0, 2})) return bind(Op::Compacted, report, i32);
        if (name == "get_Concurrent" && sig.end({0x20, 0, 2})) return bind(Op::Concurrent, report, i32);
        if (name == "get_PauseTimePercentage" && sig.end({0x20, 0, 13}))
            return bind(Op::Percent, report, {Kind::F64});
        if (name == "get_GenerationInfo" && sig.take({0x20, 0}) && report_span(sig, "GCGenerationInfo"))
            return bind(Op::Generations, report, {Kind::GenerationView});
        if (name == "get_PauseDurations" && sig.take({0x20, 0}) && report_span(sig, "TimeSpan"))
            return bind(Op::Pauses, report, {Kind::PauseView});
        if (!sig.end({0x20, 0, 10})) return false;
        constexpr std::pair<std::string_view, Op> fields[] = {
            {"get_Index", Op::Index}, {"get_HeapSizeBytes", Op::Size},
            {"get_FragmentedBytes", Op::Fragmented}, {"get_TotalCommittedBytes", Op::Committed},
            {"get_TotalAvailableMemoryBytes", Op::Available}, {"get_PromotedBytes", Op::Promoted},
            {"get_PinnedObjectsCount", Op::Pinned}, {"get_FinalizationPendingCount", Op::Pending},
        };
        for (const auto& field : fields)
            if (name == field.first) return bind(field.second, report, {Kind::I64});
        return false;
    }
    if (request.runtime_owner("GCGenerationInfo") && sig.end({0x20, 0, 10})) {
        const Type owner{Kind::GenerationRecord}, i64{Kind::I64};
        if (name == "get_SizeBeforeBytes") return bind(Op::SizeBefore, owner, i64);
        if (name == "get_SizeAfterBytes") return bind(Op::SizeAfter, owner, i64);
        if (name == "get_FragmentationBeforeBytes") return bind(Op::FragmentationBefore, owner, i64);
        if (name == "get_FragmentationAfterBytes") return bind(Op::FragmentationAfter, owner, i64);
        return false;
    }
    const auto row = request.parent >> 3;
    const auto& t = request.module.tables;
    if ((request.parent & 7) != 4 || !row || row > t.count(27)) return false;
    Shape spec(request.module, t.blob(t.get(27, row, 0)));
    auto alternative = spec;
    const bool generation = report_span(spec, "GCGenerationInfo");
    if (!generation && !report_span(alternative, "TimeSpan")) return false;
    const Type owner{generation ? Kind::GenerationView : Kind::PauseView};
    if (name == "get_Length" && sig.end({0x20, 0, 8})) return bind(Op::Length, owner, i32);
    if (name == "get_IsEmpty" && sig.end({0x20, 0, 2})) return bind(Op::Empty, owner, i32);
    if (name == "get_Item" && sig.take({0x20, 1, 0x1f}) &&
        sig.runtime("InAttribute", "System.Runtime.InteropServices") && sig.end({0x10, 0x13, 0, 8}))
        return bind(Op::Item, owner, {generation ? Kind::GenerationItem : Kind::PauseItem}, {i32});
    return false;
}
}  // namespace novaclr::vm::typed
#endif
