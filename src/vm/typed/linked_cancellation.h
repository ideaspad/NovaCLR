#ifndef NOVACLR_VM_TYPED_LINKED_CANCELLATION_H
#define NOVACLR_VM_TYPED_LINKED_CANCELLATION_H

#include "vm/typed/plan.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace novaclr::vm::typed {

// Verified CoreLib 10.0.14 IL closure for System.Threading.CancellationToken,
// CancellationTokenSource, CancellationTokenRegistration, and
// System.OperationCanceledException.
class LinkedCancellation final {
public:
    enum class Entry : uint8_t {
        TokenNone, TokenCtorBool, TokenCanBeCanceled, TokenIsCancellationRequested,
        TokenThrowIfCancellationRequested, TokenEquals, TokenOpEquality, TokenOpInequality,
        TokenGetHashCode,
        TokenRegisterAction, TokenRegisterActionSync,
        TokenRegisterState, TokenRegisterStateSync, TokenUnsafeRegisterState,
        SourceCtor, SourceGetToken, SourceIsCancellationRequested,
        SourceCancel, SourceCancelThrow, SourceDispose, SourceTryReset,
        SourceCreateLinked1, SourceCreateLinked2,
        RegGetToken, RegUnregister, RegDispose, RegDisposeAsync,
        RegEquals, RegOpEquality, RegOpInequality, RegGetHashCode,
        OceGetToken, OceCtor0, OceCtorMsg, OceCtorMsgInner,
        OceCtorTok, OceCtorMsgTok, OceCtorMsgInnerTok,
        Count
    };

    struct Handler {
        uint32_t flags = 0; // 0 = catch, 1 = filter, 2 = finally
        uint32_t try_start = 0;
        uint32_t try_end = 0;
        uint32_t handler_start = 0;
        uint32_t handler_end = 0;
        uint32_t filter_or_type = 0;
    };

    struct Body {
        const Method* method = nullptr;
        uint32_t token = 0;
        uint32_t local_count = 0;
        std::vector<uint8_t> code;
        std::vector<Handler> handlers;
    };

    struct Graph {
        const Module* core = nullptr;
        size_t bytes = 0;
        std::vector<Body> bodies; // sorted by token
        std::vector<const Method*> services; // sorted by token
        std::map<uint32_t, std::u16string> literals;
        const Body* find(uint32_t token) const noexcept;
        const Method* service(uint32_t token) const noexcept;
        const Method* method(uint32_t token) const noexcept;
    };

    static bool candidate(const Module& module, const Call& call);
    static bool constrained_candidate(const Call& call);
    static bool dispose_interface_candidate(const Call& call);
    static Entry entry_for_token(uint32_t token) noexcept;
    static std::shared_ptr<const Graph> build(const Module& core);

    LinkedCancellation(std::shared_ptr<const Graph> graph, Entry entry, uint32_t target_token, const Call& call);

    const Graph& graph() const noexcept { return *graph_; }
    const Module& core() const noexcept { return *graph_->core; }
    const Image& image() const noexcept { return graph_->core->image; }
    const Method& target() const noexcept { return *target_; }
    Entry entry() const noexcept { return entry_; }
    uint32_t target_token() const noexcept { return target_token_; }
    size_t bytes() const noexcept { return graph_->bytes; }
    bool matches(const Call& call) const noexcept;

private:
    std::shared_ptr<const Graph> graph_;
    Entry entry_;
    uint32_t target_token_;
    const Method* target_;
    Builtin builtin_;
    uint32_t id_;
    Type owner_;
    Signature signature_;
};

}  // namespace novaclr::vm::typed

#endif
