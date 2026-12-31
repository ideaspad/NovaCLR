#include "static_binding.h"

#include "mixed_calls.h"
#include "aot/static_package.h"
#include "prepare/managed_plan.h"

#include <cstring>

namespace novaclr::runtime {
namespace {

using Index = std::uint32_t;
using Selection = aot::Selection;

aot::MixedPackage check_inputs(const types::BindingScope& scope, const aot::StaticPackage& source) {
    if (!aot::runtime_target() || source.target != aot::runtime_target() || source.protocol != 3 ||
        (source.target == aot::wasm32 && source.managed) ||
        (source.selection != Selection::Root && source.selection != Selection::Callees &&
         source.selection != Selection::All)) {
        throw Failure{Error::Unsupported, "Unsupported static package protocol"};
    }
    if (source.managed != static_cast<Index>(scope.core_library().has_value()) ||
        scope.is_framework(0)) {
        throw Failure{Error::BadImage, "Static package framework mismatch"};
    }
    constexpr Index max_proof_words = (64u << 20) / sizeof(Index);
    if (source.word_count > max_proof_words || source.symbol_count > prepare::PlanLimits{}.methods) {
        throw Failure{Error::LimitExceeded, "Static package record limit exceeded"};
    }
    if (!source.image_count || source.image_count > scope.image_count() || !source.images ||
        !source.words || !source.word_count) {
        throw Failure{Error::BadImage, "Incomplete static package proof"};
    }
    if (!source.symbol_count || !source.symbols) {
        throw Failure{Error::ResolutionFailed, "No linked static package symbols"};
    }

    // Compare the user files before resolving tokens into a possibly different
    // build. The full ordered directory and framework grants are rechecked
    // by the mixed verifier alongside the typed closure and resume points.
    aot::MixedPackage package{source.target, source.protocol, {}, {}};
    auto& proof = package.proof;
    for (Index i = 0; i < scope.image_count(); ++i) {
        if (scope.is_framework(i)) {
            continue;
        }
        if (proof.images.size() == source.image_count) {
            throw Failure{Error::BadImage, "Unexpected static package input"};
        }
        const auto expected = source.images[proof.images.size()];
        const auto actual = scope.image(i).file();
        if (!expected.data || expected.size != actual.size ||
            std::memcmp(actual.data, expected.data, actual.size) != 0) {
            throw Failure{Error::BadImage, "Static package input mismatch", unknown_offset,
                          unknown_offset, 0, 0, i};
        }
        proof.images.push_back(actual);
    }
    if (proof.images.size() != source.image_count) {
        throw Failure{Error::BadImage, "Missing static package input"};
    }
    proof.words.assign(source.words, source.words + source.word_count);
    package.symbols.reserve(source.symbol_count);
    for (Index i = 0; i < source.symbol_count; ++i) {
        const auto& row = source.symbols[i];
        package.symbols.push_back({row.method, row.token, row.entry});
    }
    return package;
}

}  // namespace

CallProgram bind_static(types::InstantiationTable& types, vm::StaticState& statics,
                        Index package_id) {
    const auto* source = aot::linked_package();
    if (!source || !package_id || source->package_id != package_id) {
        throw Failure{Error::Unsupported, "Static package not linked"};
    }
    const auto& scope = types.scope();
    const auto package = check_inputs(scope, *source);
    const auto& image = scope.image(0);
    const auto method = image.method(source->token);
    if (!method.is_i32 || (method.flags & 0x17) != 0x16 ||
        (image.tables().column(method.owner, 0) & 7) != 1) {
        throw Failure{Error::ResolutionFailed, "Expected a public static i32 root", unknown_offset,
                      unknown_offset, source->token, 0, 0};
    }
    const auto entry = types.entry({0, source->token});
    const auto plan = source->managed ? prepare::plan_managed(types, entry)
                                      : prepare::plan_calls(types, entry);
    std::vector<Index> selected;
    for (const auto& row : plan.methods) {
        if (source->selection == Selection::All ||
            (row.id == entry) == (source->selection == Selection::Root)) {
            selected.push_back(row.id);
        }
    }
    return compile_mixed_plan(plan, types, statics, selected, package);
}

}  // namespace novaclr::runtime
