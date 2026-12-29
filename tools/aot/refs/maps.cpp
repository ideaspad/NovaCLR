#include "maps.h"

namespace novaclr::aot::refs {
namespace {

using sem::Kind;
using sem::Op;

constexpr uint64_t bit(uint32_t reg) {
    return uint64_t{1} << reg;
}

static_assert(sem::max_registers < 64);

std::vector<Point> analyze_method(const sem::Plan& plan, uint32_t token,
                                  const sem::Function& fn) {
    if (!fn.regions.clauses().empty()) {
        throw ir::Error{5, token, 0, "reference AOT does not support handlers"};
    }

    // The verifier assigns stack locations to registers. First classify
    // registers before each op, then eliminate dead slots in reverse order.
    uint64_t owners = 0;
    uint64_t interiors = 0;
    for (uint32_t i = 0; i < fn.arguments.size(); ++i) {
        if (fn.arguments[i] != Kind::Int) {
            owners |= bit(i);
        }
    }
    std::vector<Point> points;
    points.reserve(fn.code.size());
    for (const auto& ins : fn.code) {
        points.push_back({ins.il_offset, owners, interiors});
        const auto dest = bit(ins.reg);
        bool owner = false;
        bool interior = false;
        switch (ins.op) {
        case Op::Move:
            owner = (owners & bit(ins.operand)) != 0;
            interior = (interiors & bit(ins.operand)) != 0;
            break;
        case Op::NewArray: case Op::Convert: case Op::Null:
            owner = true;
            break;
        case Op::Item:
            interior = true;
            break;
        case Op::Constant: case Op::Call: case Op::Load: case Op::Add: case Op::Multiply:
        case Op::Store: case Op::Return:
            break;
        default:
            throw ir::Error{5, token, ins.il_offset, "unsupported reference AOT operation"};
        }
        owners = (owners & ~dest) | (owner ? dest : 0);
        interiors = (interiors & ~dest) | (interior ? dest : 0);
    }
    uint64_t live = 0;
    for (size_t i = fn.code.size(); i-- != 0;) {
        const auto& ins = fn.code[i];
        const auto reg = ins.reg;
        live &= ~bit(reg);
        switch (ins.op) {
        case Op::Constant: case Op::Null: break;
        case Op::Move: live |= bit(ins.operand); break;
        case Op::Store: live |= bit(reg) | bit(reg + 1) | bit(reg + 2); break;
        case Op::Add: case Op::Multiply: case Op::Item:
            live |= bit(reg) | bit(reg + 1);
            break;
        case Op::Call:
            for (uint32_t j = 0; j < plan.at(ins.operand).arguments.size(); ++j) {
                live |= bit(reg + j);
            }
            break;
        default: live |= bit(reg); break;
        }
        points[i].owners &= live;
        points[i].interiors &= live;
    }
    return points;
}

}  // namespace

Maps analyze(const sem::Plan& plan, uint32_t entry) {
    for (const auto kind : plan.at(entry).arguments) {
        if (kind != Kind::Int) {
            throw ir::Error{5, entry, 0, "only scalar inputs accepted"};
        }
    }
    Maps maps;
    for (const auto& [token, fn] : plan) {
        maps.emplace(token, analyze_method(plan, token, fn));
    }
    return maps;
}

}  // namespace novaclr::aot::refs
