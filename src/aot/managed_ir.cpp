#include "managed_ir.h"

#include "base/kernel.h"

#include <algorithm>
#include <initializer_list>

namespace novaclr::aot {
namespace {

using Word = std::uint32_t;
using ir::ManagedOp;
using ir::Op;

[[noreturn]] void invalid(Word offset) {
    throw Failure{Error::BadImage, "Invalid compiled continuation or site map", unknown_offset, offset};
}

Word count(std::size_t size) {
    if (size > UINT32_MAX) {
        throw Failure{Error::LimitExceeded, "Compiled plan exceeds index range"};
    }
    return static_cast<Word>(size);
}

void check_site(const ir::ManagedSite& site, const ir::Instruction& ins, Word slots) {
    if (site.il_offset != ins.il_offset || site.source != ins.x || site.count != ins.z ||
        site.source > slots || site.count > slots - site.source ||
        (site.result.kind == ir::Kind::Void ? site.destination != 0 : site.destination >= slots)) {
        invalid(ins.il_offset);
    }
    if (!site.input_facts.empty() &&
        (site.input_facts.size() != site.count ||
         (site.op != ManagedOp::Call && site.op != ManagedOp::CallVirt &&
          site.op != ManagedOp::NewObject && site.op != ManagedOp::NewDelegate &&
          site.op != ManagedOp::InvokeDelegate && site.op != ManagedOp::LoadVirtualFunction))) {
        invalid(ins.il_offset);
    }
    Word next = 0;
    for (const auto& root : site.roots) {
        const auto kind = root.value.kind;
        if (root.slot < next || root.slot >= slots ||
            (kind != ir::Kind::Ref && kind != ir::Kind::ByRef && kind != ir::Kind::Value &&
             kind != ir::Kind::Resource && kind != ir::Kind::TypedRef)) {
            invalid(ins.il_offset);
        }
        next = root.slot + 1;
    }
}

}  // namespace

std::vector<bool> managed_resume_points(const ir::CheckedMethod& method) {
    const auto& code = method.instructions;
    if (code.empty()) {
        invalid(unknown_offset);
    }
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].il_offset == unknown_offset || (i && code[i - 1].il_offset >= code[i].il_offset)) {
            invalid(code[i].il_offset);
        }
    }
    std::vector<bool> resume(code.size());
    resume[0] = true;
    const auto target = [&](Word offset) {
        const auto it = std::lower_bound(code.begin(), code.end(), offset,
            [](const ir::Instruction& ins, Word key) { return ins.il_offset < key; });
        if (it == code.end() || it->il_offset != offset) {
            invalid(offset);
        }
        resume[static_cast<std::size_t>(it - code.begin())] = true;
    };
    for (const auto& region : method.regions) {
        target(region.handler_offset);
        if (region.flags == 1) {
            target(region.type_or_filter);
        }
    }
    std::size_t sites = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const auto& ins = code[i];
        if (ins.op == Op::Managed) {
            if (ins.y != sites || sites >= method.sites.size()) {
                invalid(ins.il_offset);
            }
            const auto& site = method.sites[sites++];
            check_site(site, ins, method.slot_count);
            constexpr auto dynamic = UINT64_C(0x100000000);
            if (site.op != ManagedOp::Switch &&
                (!site.switch_targets.empty() || site.switch_selector != dynamic ||
                 site.switch_fallthrough != unknown_offset)) {
                invalid(ins.il_offset);
            }
            if (site.binding.transfer != ir::CallTransfer::Normal) {
                if (site.op != ManagedOp::Call || (site.binding.transfer != ir::CallTransfer::Tail &&
                    site.binding.transfer != ir::CallTransfer::Jump)) invalid(ins.il_offset);
                // Frame replacement never bypasses the site checks above.
                continue;
            }
            switch (site.op) {
                case ManagedOp::Switch: {
                    if (site.count != 1 || site.result.kind != ir::Kind::Void ||
                        site.binding.symbol || site.binding.service) invalid(ins.il_offset);
                    // Preserve selector order, including repeated and elided
                    // edges. Only the checked live successors can be resumed.
                    const auto selector = site.switch_selector;
                    if (selector > dynamic || site.switch_fallthrough == unknown_offset ||
                        site.switch_fallthrough <= ins.il_offset) {
                        invalid(ins.il_offset);
                    }
                    for (std::size_t j = 0; j < site.switch_targets.size(); ++j) {
                        if (site.switch_targets[j] == unknown_offset) invalid(ins.il_offset);
                        if (selector == dynamic || selector == j) target(site.switch_targets[j]);
                    }
                    if (selector == dynamic || selector >= site.switch_targets.size()) {
                        if (i + 1 == code.size() || code[i + 1].il_offset != site.switch_fallthrough) {
                            invalid(ins.il_offset);
                        }
                        resume[i + 1] = true;
                    }
                    continue;
                }
                case ManagedOp::Leave:
                    target(site.binding.symbol);
                    continue;
                case ManagedOp::Return:
                case ManagedOp::Throw:
                case ManagedOp::Rethrow:
                case ManagedOp::EndFilter:
                case ManagedOp::EndFinally:
                    continue;
                default: break;
            }
        } else if (ins.op != Op::Call && ins.op != Op::LoadStatic && ins.op != Op::StoreStatic) {
            continue;
        }
        if (i + 1 == code.size()) {
            invalid(ins.il_offset);
        }
        resume[i + 1] = true;
    }
    if (sites != method.sites.size()) {
        invalid(unknown_offset);
    }
    return resume;
}

std::vector<Word> describe_managed_ir(const ir::CheckedMethod& method) {
    const auto resume = managed_resume_points(method);
    std::vector<Word> words;
    const auto put = [&](std::initializer_list<Word> values) {
        words.insert(words.end(), values);
    };
    // Decompose complete records. Adding another verifier field requires
    // an explicit decision about proof identity at this boundary.
    const auto type = [&](const ir::ValueType& value) {
        const auto& [kind, id, readonly_byref] = value;
        put({static_cast<Word>(kind), id, readonly_byref});
    };
    // Version 5 has no symbolic lengths. Version 6 retains one key for
    // each fact in this method, including zeros, in the exact traversal
    // order below. Keys never identify a region across method boundaries.
    // Version 8 appends high 32-bit IEEE-754 payloads whenever an F64 fact
    // or nonzero high_bits field is present, preserving v5/v6/v7 hashes.
    std::vector<Word> keys;
    std::vector<Word> order;
    std::vector<Word> high_bits;
    bool ordered = false;
    bool extended = false;
    bool wide_float = false;
    const auto fact = [&](const ir::Fact& value) {
        const auto& [kind, bits, element_type, object_type, length_key, order_key, high] = value;
        put({static_cast<Word>(kind), bits, element_type, object_type});
        keys.push_back(length_key);
        order.push_back(order_key);
        high_bits.push_back(high);
        ordered |= order_key != 0;
        extended |= length_key != 0 || kind == ir::FactKind::NativeLength ||
                    kind == ir::FactKind::BelowUnsigned;
        wide_float |= high != 0 || kind == ir::FactKind::F64;
    };
    put({5u, method.argument_count, method.local_count, method.slot_count,
         method.init_locals, method.returns_value, count(method.instructions.size())});
    for (std::size_t i = 0; i < method.instructions.size(); ++i) {
        const auto& ins = method.instructions[i];
        put({static_cast<Word>(ins.op), ins.x, ins.y, ins.z, ins.il_offset, resume[i]});
    }
    put({count(method.blocks.size())});
    for (const auto& block : method.blocks) {
        put({block.first, block.count, block.stack_height});
    }
    put({count(method.locals.size())});
    for (const auto& local : method.locals) {
        type(local);
    }
    put({count(method.proofs.size())});
    for (const auto& proof : method.proofs) {
        put({proof.il_offset, static_cast<Word>(proof.op)});
        fact(proof.left);
        fact(proof.right);
        put({proof.taken, proof.target_il, proof.fallthrough_il});
    }
    put({count(method.regions.size())});
    for (const auto& region : method.regions) {
        put({region.flags, region.try_offset, region.try_length, region.handler_offset,
             region.handler_length, region.type_or_filter});
    }
    put({count(method.sites.size())});
    for (const auto& site : method.sites) {
        put({static_cast<Word>(site.op), site.il_offset, site.source, site.count, site.destination});
        type(site.result);
        const auto& [symbol, owner, value, parameters, service, constrained_type, receiver_type,
                     constructor, delegate, function, string_length, writes_last_argument, writes_receiver,
                     numeric, unaligned, readonly_element, transfer, vararg_start, returns_typed_reference,
                     argument_frame, nonzero_result, host_callback, readonly_field, readonly_receiver] =
            site.binding;
        put({symbol, service, constrained_type, receiver_type, constructor, delegate, function,
             string_length, writes_last_argument, writes_receiver, static_cast<Word>(numeric), unaligned,
             readonly_element, static_cast<Word>(transfer), vararg_start, returns_typed_reference,
             argument_frame, nonzero_result, host_callback, readonly_field, readonly_receiver});
        type(owner);
        type(value);
        put({count(parameters.size())});
        for (const auto& parameter : parameters) {
            type(parameter);
        }
        put({count(site.input_facts.size())});
        for (const auto& input : site.input_facts) {
            fact(input);
        }
        if (site.op == ManagedOp::Switch) {
            put({static_cast<Word>(site.switch_selector), static_cast<Word>(site.switch_selector >> 32),
                 site.switch_fallthrough, count(site.switch_targets.size())});
            words.insert(words.end(), site.switch_targets.begin(), site.switch_targets.end());
        }
        // The physical home is the same slot before the charged transfer.
        // No VM pointer or generated function address participates in proof.
        put({0x524f4f54u, site.il_offset, count(site.roots.size())});
        for (const auto& root : site.roots) {
            put({root.slot});
            type(root.value);
        }
    }
    if (extended || ordered || wide_float) {
        words.front() = 6;
        put({0x4e434c31u, count(keys.size())});
        words.insert(words.end(), keys.begin(), keys.end());
    }
    if (ordered || wide_float) {
        words.front() = 7;
        put({0x4e434f31u, count(order.size())});
        words.insert(words.end(), order.begin(), order.end());
    }
    if (wide_float) {
        words.front() = 8;
        put({0x4e434631u, count(high_bits.size())});
        words.insert(words.end(), high_bits.begin(), high_bits.end());
    }
    return words;
}

}  // namespace novaclr::aot
