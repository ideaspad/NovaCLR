#include "eh_verify.h"

#include <algorithm>
#include <cstdint>

namespace novaclr::il {
namespace {

using Index = std::uint32_t;

[[noreturn]] void invalid(Index il, const char* reason) {
    throw Failure{Error::BadImage, reason, unknown_offset, il};
}

enum class Kind { Body, Try, Catch, Filter, Cleanup };

struct Range {
    Kind kind;
    Index begin, end;  // Half-open range, both expressed in IL bytes.
    Index first, last; // Clause indices. Only a try may have multiple clauses.
    Index parent = 0;
    Index handler = 0; // Nearest enclosing handler, including this range.
    Index barrier = 0; // A leave cannot cross a filter, finally or fault.
    Index entry = 0;   // Enclosing scope before entering tries starting at begin.
};

struct Parts {
    Index guarded = 0;
    Index handler = 0;
    Index filter = 0;
};

// The decoded offsets include the first prefix. A boundary between a prefix
// and its instruction, or inside any operand, must fail even in dead code.
Index instruction_at(const std::vector<Decoded>& code, Index il) {
    const auto it = std::lower_bound(code.begin(), code.end(), il,
        [](const Decoded& item, Index offset) { return item.il_offset < offset; });
    if (it == code.end() || it->il_offset != il) {
        invalid(il, "EH boundary is not an instruction");
    }
    return static_cast<Index>(it - code.begin());
}

std::vector<Range> collect(const std::vector<Decoded>& code,
                           const std::vector<ir::ExceptionRegion>& regions) {
    const Index end = code.back().next_offset;
    std::vector<Range> ranges;
    const auto add = [&](Kind kind, Index start, Index length, Index clause) {
        if (length == 0 || start >= end || length > end - start) {
            invalid(start, "Invalid exception region extent");
        }
        instruction_at(code, start);
        if (start + length != end) {
            instruction_at(code, start + length);
        }
        ranges.push_back({kind, start, start + length, clause, clause});
    };
    for (Index i = 0; i < regions.size(); ++i) {
        const auto& r = regions[i];
        add(Kind::Try, r.try_offset, r.try_length, i);
        if (r.flags == 1) {
            if (r.type_or_filter >= r.handler_offset) {
                invalid(r.handler_offset, "Invalid filter range");
            }
            add(Kind::Filter, r.type_or_filter, r.handler_offset - r.type_or_filter, i);
            const auto after = instruction_at(code, r.handler_offset);
            if (code[after - 1].code != Code::Endfilter) {
                invalid(code[after - 1].il_offset, "Filter must end with endfilter");
            }
        } else if (r.flags == 0) {
            if (r.type_or_filter == 0) {
                invalid(r.handler_offset, "Missing bound catch type");
            }
        } else if ((r.flags != 2 && r.flags != 4) || r.type_or_filter != 0) {
            invalid(r.handler_offset, "Invalid exception handler descriptor");
        }
        add(r.flags < 2 ? Kind::Catch : Kind::Cleanup, r.handler_offset, r.handler_length, i);
    }
    std::sort(ranges.begin(), ranges.end(), [](const Range& a, const Range& b) {
        if (a.begin != b.begin) {
            return a.begin < b.begin;
        }
        if (a.end != b.end) {
            return a.end > b.end;
        }
        return a.first < b.first;
    });
    return ranges;
}

struct Tree {
    std::vector<Range> nodes;
    // Catch handlers for each canonical try, in lexical order. Used only for
    // the leave exception permitting re-entry into a catch's associated try.
    std::vector<std::vector<Index>> catches;

    bool contains(Index outer, Index inner) const {
        return outer == 0 || (nodes[outer].begin <= nodes[inner].begin && nodes[inner].end <= nodes[outer].end);
    }

    bool catches_for(Index guarded, Index source) const {
        const auto& list = catches[guarded];
        const auto it = std::upper_bound(list.begin(), list.end(), source);
        return it != list.begin() && contains(*(it - 1), source);
    }

    void edge(Index from, Index to, Index target, Index site, bool leave) const {
        if (from == to) {
            return;
        }
        const auto& dest = nodes[to];
        // A branch may enter one or more tries at their common first
        // instruction. It must not skip an intervening outer try's start.
        const Index entry = target == dest.begin ? dest.entry : to;
        if (!leave) {
            if (!contains(from, to) || !contains(entry, from)) {
                invalid(site, "Branch crosses exception region boundary");
            }
        } else if (nodes[from].barrier != dest.barrier ||
                   (!contains(entry, from) && !catches_for(entry, from))) {
            invalid(site, "Illegal leave across exception regions");
        }
    }
};

Tree build_tree(const std::vector<Decoded>& code, const std::vector<ir::ExceptionRegion>& regions) {
    Tree tree;
    auto& nodes = tree.nodes;
    nodes.push_back({Kind::Body, 0, code.back().next_offset, 0, 0});
    std::vector<Parts> parts(regions.size());
    Index current = 0;
    Index previous_handler = unknown_offset;
    for (Range r : collect(code, regions)) {
        while (current && r.begin >= nodes[current].end) {
            current = nodes[current].parent;
        }
        auto& enclosing = nodes[current];
        if (r.end > enclosing.end) {
            invalid(r.begin, "Partially overlapping exception regions");
        }
        auto& p = parts[r.first];
        if (current && r.begin == enclosing.begin && r.end == enclosing.end) {
            if (r.kind != Kind::Try || enclosing.kind != Kind::Try ||
                regions[r.first].flags > 1 || regions[enclosing.first].flags > 1) {
                invalid(r.begin, "Conflicting exception regions");
            }
            enclosing.last = r.last;
            p.guarded = current;
            continue;
        }
        if (enclosing.kind == Kind::Filter) {
            invalid(r.begin, "Nested exception region in a filter");
        }
        const auto id = static_cast<Index>(nodes.size());
        r.parent = current;
        r.handler = r.kind == Kind::Try ? enclosing.handler : id;
        r.barrier = r.kind == Kind::Filter || r.kind == Kind::Cleanup ? id : enclosing.barrier;
        if (r.kind == Kind::Try) {
            p.guarded = id;
            r.entry = enclosing.kind == Kind::Try && enclosing.begin == r.begin ? enclosing.entry : current;
        } else {
            if (r.begin == previous_handler) {
                invalid(r.begin, "Shared exception handler start");
            }
            previous_handler = r.begin;
            r.entry = id;
            if (r.kind == Kind::Filter) {
                p.filter = id;
            } else {
                p.handler = id;
            }
        }
        nodes.push_back(r);
        current = id;
    }
    for (const auto& p : parts) {
        const auto& t = nodes[p.guarded];
        if (t.parent != nodes[p.handler].parent || (p.filter && t.parent != nodes[p.filter].parent)) {
            invalid(t.begin, "Exception clause spans different enclosing regions");
        }
        if (t.parent && t.last >= nodes[t.parent].first) {
            invalid(t.begin, "Inner exception clause must precede its enclosing clause");
        }
    }
    tree.catches.resize(nodes.size());
    for (Index i = 1; i < nodes.size(); ++i) {
        if (nodes[i].kind == Kind::Catch) {
            tree.catches[parts[nodes[i].first].guarded].push_back(i);
        }
    }
    return tree;
}

void verify_instruction(const Decoded& op, const Tree& tree, Index owner) {
    const auto& r = tree.nodes[owner];
    const Kind handler = tree.nodes[r.handler].kind;
    const Index site = op.il_offset;
    if (owner && (op.code == Code::Ret || op.code == Code::Jmp)) {
        invalid(site, "Return inside an exception region");
    }
    if (op.code == Code::Endfilter && (r.kind != Kind::Filter || op.next_offset != r.end)) {
        invalid(site, "Misplaced endfilter");
    }
    if (op.code == Code::Endfinally && r.kind != Kind::Cleanup) {
        invalid(site, "Misplaced endfinally");
    }
    if (op.code == Code::Rethrow && handler != Kind::Catch) {
        invalid(site, "Rethrow outside catch");
    }
    if (op.code == Code::Localloc && r.handler) {
        invalid(site, "Localloc in exception handler");
    }
    if (owner) {
        for (const auto& prefix : op.prefixes) {
            if (prefix.code == Code::Tail) {
                invalid(site, "Tail call inside exception region");
            }
        }
    }
}

bool falls_through(Code op) {
    return op != Code::Ret && op != Code::Jmp && op != Code::Br && op != Code::Leave &&
           op != Code::Endfinally && op != Code::Endfilter && op != Code::Throw && op != Code::Rethrow;
}

}  // namespace

void verify_regions(const std::vector<Decoded>& code, const std::vector<ir::ExceptionRegion>& regions) {
    if (code.empty()) {
        invalid(0, "Empty method");
    }
    const Tree tree = build_tree(code, regions);
    std::vector<Index> owners;
    owners.reserve(code.size());
    Index current = 0;
    Index next = 1;
    for (const auto& op : code) {
        while (current && op.il_offset >= tree.nodes[current].end) {
            current = tree.nodes[current].parent;
        }
        while (next < tree.nodes.size() && tree.nodes[next].begin == op.il_offset) {
            current = next++;
        }
        owners.push_back(current);
    }
    tree.edge(0, owners.front(), 0, 0, false);
    for (Index i = 0; i < code.size(); ++i) {
        const auto& op = code[i];
        verify_instruction(op, tree, owners[i]);
        if (op.code == Code::Leave || (op.code >= Code::Br && op.code <= Code::BltUn)) {
            tree.edge(owners[i], owners[instruction_at(code, op.operand)], op.operand, op.il_offset,
                      op.code == Code::Leave);
        }
        for (const auto target : op.targets) {
            tree.edge(owners[i], owners[instruction_at(code, target)], target, op.il_offset, false);
        }
        if (falls_through(op.code)) {
            if (i + 1 == code.size()) {
                invalid(op.il_offset, "Control falls past method end");
            }
            tree.edge(owners[i], owners[i + 1], op.next_offset, op.il_offset, false);
        }
    }
}

}  // namespace novaclr::il
