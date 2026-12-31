#include "il/borrow.h"
#include "interp/slot_code.h"

#include <cstdio>
#include <cstdlib>

namespace {
using namespace novaclr;
using ir::Kind;
using Index = std::uint32_t;
using IL = std::vector<std::uint8_t>;
constexpr ir::ValueType i32{Kind::I32, 1};
constexpr ir::ValueType pointer{Kind::ByRef, 1};
constexpr ir::ValueType controlled{Kind::ByRef, 1, true};
constexpr ir::ValueType value{Kind::Value, 2};
constexpr ir::ValueType array{Kind::Ref, 3};

void check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "Borrow verification failed: %s\n", message);
        std::exit(1);
    }
}

ir::ManagedBinding bind(void*, ir::ManagedOp op, Index token, Index) {
    ir::ManagedBinding binding;
    binding.symbol = token;
    if (op == ir::ManagedOp::LoadField || op == ir::ManagedOp::StoreField) {
        binding.owner = value;
        binding.value = token == 0x04000002 ? controlled : pointer;
    } else if (op == ir::ManagedOp::FieldAddress && token == 0x04000003) {
        binding.owner = value;
        binding.value = i32;
    } else if (op == ir::ManagedOp::FieldAddress && token == 0x04000004) {
        binding.owner = {Kind::Value, 4};
        binding.value = value;
    } else if (op == ir::ManagedOp::ElementAddress || op == ir::ManagedOp::FieldAddress) {
        binding.owner = array;
        binding.value = i32;
    } else if (op == ir::ManagedOp::InitObject) {
        binding.value = value;
    } else if (op == ir::ManagedOp::CallVirt && token == 0x06000010) {
        binding.owner = array;
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x06000011) {
        binding.parameters = {pointer, {Kind::NativeInt, 5}};
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x06000012) {
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x06000015) {
        binding.parameters = {array};
        binding.value = array;
    } else if (op == ir::ManagedOp::Call && token == 0x06000016) {
        binding.parameters = {pointer, i32, pointer};
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x06000017) {
        binding.value = {Kind::ByRef, 2};
    } else if (op == ir::ManagedOp::NewObject) {
        binding.owner = value;
        binding.value = token == 0x06000003 ? ir::ValueType{} : value;
        binding.constructor = true;
        binding.parameters = {pointer, i32, token == 0x06000004 ? controlled : pointer};
        if (token == 0x06000013 || token == 0x06000014) binding.parameters = {pointer, i32};
    } else {
        binding.parameters = {pointer};
        binding.value = pointer;
    }
    return binding;
}

il::ReturnOrigins analyze(const IL& bytes, const il::ManagedInput& signature, bool initialized = true) {
    const il::VerifyInput input{{bytes.data(), static_cast<Index>(bytes.size())},
        static_cast<Index>(signature.arguments.size()), static_cast<Index>(signature.locals.size()),
        4, initialized, true, nullptr, nullptr, &signature};
    const auto checked = il::verify(input);
    (void)interp::encode(checked);
    return il::verify_borrow_return(input, il::decode(input.il));
}

void denied(const IL& bytes, const il::ManagedInput& signature, Index offset,
            Error code = Error::Unsupported, bool initialized = true) {
    try {
        (void)analyze(bytes, signature, initialized);
    } catch (const Failure& failure) {
        if (failure.il_offset != offset || failure.code != code || failure.steps) {
            std::fprintf(stderr, "expected %u +%u, saw %u +%u %s\n",
                         static_cast<Index>(code), offset, static_cast<Index>(failure.code),
                         failure.il_offset, failure.reason);
            std::exit(1);
        }
        return;
    }
    check(false, "unproved origin admitted");
}

void constructors() {
    const auto accepts = [](const IL& bytes) {
        Index remaining = 1024;
        return il::copies_constructor_inputs(il::decode({bytes.data(), static_cast<Index>(bytes.size())}),
                                             3, remaining);
    };
    check(accepts({2, 3, 0x7d, 1, 0, 0, 4, 2, 5, 0x7d, 2, 0, 0, 4, 0x2a}),
          "multiple borrowed fields");
    check(accepts({2, 0x25, 5, 0x7d, 2, 0, 0, 4, 0, 3, 0x7d, 1, 0, 0, 4, 0x2a}),
          "different order with a duplicated receiver");
    check(!accepts({2, 2, 0x7d, 1, 0, 0, 4, 0x2a}), "receiver address stored as field");
    check(!accepts({2, 0x0f, 2, 0x7d, 1, 0, 0, 4, 0x2a}), "constructor argument slot escaped");
    check(!accepts({3, 5, 0x7d, 1, 0, 0, 4, 0x2a}), "different receiver");
    check(!accepts({2, 3, 0x28, 1, 0, 0, 6, 0x7d, 1, 0, 0, 4, 0x2a}),
          "unsummarized callee changed source");
    check(!accepts({2, 3, 0x7d, 1, 0, 0, 4, 2, 0x2a}), "unconsumed address");
    check(accepts({2, 4, 0x2c, 3, 3, 0x2b, 1, 5, 0x7d, 1, 0, 0, 4, 0x2a}),
          "two input paths meet before store");
    check(!accepts({2, 4, 0x2c, 3, 3, 0x2b, 1, 2, 0x7d, 1, 0, 0, 4, 0x2a}),
          "a conditional path stores the receiver");
    check(!accepts({4, 0x2c, 7, 2, 3, 0x7d, 1, 0, 0, 4, 0x2a}),
          "one path reaches return without any field store");
    check(!accepts({4, 0x2c, 0xfd, 2, 3, 0x7d, 1, 0, 0, 4, 0x2a}),
          "unproved backedge");
    const IL body{2, 3, 0x7d, 1, 0, 0, 4, 0x2a};
    Index remaining = 4;
    try {
        il::copies_constructor_inputs(il::decode({body.data(), static_cast<Index>(body.size())}),
                                      1, remaining);
        check(false, "constructor analysis exceeded budget");
    } catch (const Failure& failure) {
        check(failure.code == Error::LimitExceeded && !failure.steps, "constructor budget diagnostic");
    }

    il::ManagedInput signature;
    signature.verify_borrow_return = true;
    signature.bind = bind;
    signature.bind_signature = bind;
    signature.arguments = {pointer, i32, pointer};
    signature.locals = {i32};
    signature.result = value;
    const IL make{2, 3, 4, 0x73, 1, 0, 0, 6, 0x2a};
    denied(make, signature, 3);
    signature.borrow_constructor = [](void*, const ir::ManagedBinding& constructor, Index) {
        return constructor.symbol != 0x06000002;
    };
    check(analyze(make, signature).arguments == 5, "constructor lost a borrowed input");
    denied({2, 3, 4, 0x73, 2, 0, 0, 6, 0x2a}, signature, 3); // Missing body proof.
    denied({2, 3, 4, 0x73, 3, 0, 0, 6, 0x2a}, signature, 3); // Wrong constructed type.
    denied({2, 3, 4, 0x73, 4, 0, 0, 6, 0x2a}, signature, 8, Error::BadImage);
    denied({2, 3, 0x12, 0, 0x73, 1, 0, 0, 6, 0x2a}, signature, 4);
    denied({0x0f, 1, 3, 4, 0x73, 1, 0, 0, 6, 0x2a}, signature, 4);
    signature.arguments = {pointer, i32, array};
    const IL mixed{2, 3, 4, 3, 0x8f, 1, 0, 0, 1, 0x73, 1, 0, 0, 6, 0x2a};
    const auto origins = analyze(mixed, signature);
    check(origins.arguments == 1 && origins.objects == 4, "mixed constructor owners");
}

void access_and_origins() {
    il::ManagedInput signature;
    signature.verify_borrow_return = true;
    signature.bind = bind;
    signature.bind_signature = bind;
    signature.borrow_constructor = [](void*, const ir::ManagedBinding&, Index) { return true; };
    signature.result = pointer;
    signature.arguments = {pointer, i32};
    const IL missing{0x28, 0x12, 0, 0, 6, 0x2a};
    denied(missing, signature, 0);
    signature.borrow_operation = [](void*, const ir::ManagedBinding& call, Index) {
        switch (call.symbol) {
        case 0x06000010: return il::BorrowOperation::ReadonlyInterior;
        case 0x06000011: return il::BorrowOperation::Offset;
        case 0x06000012: return il::BorrowOperation::NullLocation;
        case 0x06000013: return il::BorrowOperation::ReadonlyAggregate;
        default: return il::BorrowOperation::Unknown;
        }
    };
    check(analyze(missing, signature).null_location, "missing null-location origin");
    const IL maybe{3, 0x2c, 3, 2, 0x2b, 5, 0x28, 0x12, 0, 0, 6, 0x2a};
    const auto combined = analyze(maybe, signature);
    check(combined.null_location && combined.arguments == 1, "lost null alternative at join");
    denied({0x28, 0x12, 0, 0, 6, 0x4a, 0x26, 2, 0x2a}, signature, 5);
    signature.arguments = {array, {Kind::NativeInt, 5}, i32};
    const IL interior{2, 0x6f, 0x10, 0, 0, 6, 0x2a};
    denied(interior, signature, 6, Error::BadImage);
    signature.result = controlled;
    check(analyze(interior, signature).objects == 1, "missing readonly object origin");
    signature.result = value;
    const IL slice{2, 0x6f, 0x10, 0, 0, 6, 3, 0x28, 0x11, 0, 0, 6, 4,
                   0x73, 0x13, 0, 0, 6, 0x2a};
    const auto projected = analyze(slice, signature);
    check(projected.readonly && projected.objects == 1, "offset lost owner or access limit");
    auto writable = slice;
    writable[14] = 0x14;
    denied(writable, signature, 18, Error::BadImage);
    denied({0x28, 0x12, 0, 0, 6, 4, 0x73, 0x13, 0, 0, 6, 0x2a}, signature, 6);
    signature.locals = {value};
    const IL zero{0x12, 0, 0xfe, 0x15, 2, 0, 0, 2, 6, 0x2a};
    check(analyze(zero, signature, false).empty_value, "missing explicit default initialization");
    signature.result = pointer;
    denied({0x12, 0, 0xfe, 0x15, 2, 0, 0, 2, 6, 0x7b, 1, 0, 0, 4, 0x2a}, signature, 9);
    const IL view{2, 0x28, 0x15, 0, 0, 6, 0x7c, 1, 0, 0, 4, 0x2a};
    denied(view, signature, 11);
    signature.returns_borrowed_view = [](void*, const ir::ManagedBinding& call, Index) {
        return call.symbol == 0x06000015;
    };
    check(analyze(view, signature).objects == 1, "certified reference view lost its object");
}

void field_addresses() {
    il::ManagedInput signature;
    signature.verify_borrow_return = true;
    signature.bind = bind;
    signature.arguments = {{Kind::ByRef, 2}, i32, value};
    signature.locals = {value, pointer};
    signature.result = pointer;
    const IL project{2, 0x7c, 3, 0, 0, 4, 0x0b, 7, 0x2a};
    const auto field = analyze(project, signature);
    check(field.arguments == 1 && !field.null_aliases, "field address lost caller lifetime or retained null");
    denied({0x12, 0, 0x7c, 3, 0, 0, 4, 0x2a}, signature, 7);
    denied({0x0f, 2, 0x7c, 3, 0, 0, 4, 0x0b, 7, 0x2a}, signature, 9);
    signature.argument_facts = {{}, {ir::FactKind::I32, 1}, {}};
    denied({3, 0x2c, 3, 2, 0x2b, 2, 0x0f, 2, 0x7c, 3, 0, 0, 4, 0x2a}, signature, 13);
    signature.argument_facts.clear();

    const IL nested{2, 0x7c, 4, 0, 0, 4, 0x7c, 3, 0, 0, 4, 0x2a};
    signature.arguments = {{Kind::ByRef, 4, true}};
    denied(nested, signature, 11, Error::BadImage);
    signature.result = controlled;
    const auto origin = analyze(nested, signature);
    check(origin.arguments == 1 && origin.readonly, "nested address lost caller or write restriction");
    signature.locals = {{Kind::Value, 4}};
    denied({0x12, 0, 0x7c, 4, 0, 0, 4, 0x7c, 3, 0, 0, 4, 0x2a}, signature, 12);

    signature.arguments = {{Kind::ByRef, 2}, i32};
    signature.locals = {value};
    signature.bind_signature = bind;
    signature.borrow_operation = [](void*, const ir::ManagedBinding& call, Index) {
        return call.symbol == 0x06000017 ? il::BorrowOperation::NullLocation : il::BorrowOperation::Unknown;
    };
    const IL mixed{3, 0x2c, 3, 2, 0x2b, 5, 0x28, 0x17, 0, 0, 6, 0x7c, 3, 0, 0, 4, 0x2a};
    const auto result = analyze(mixed, signature);
    check(result.arguments == 1 && !result.null_location && !result.null_aliases,
          "a faulting path supplied a normal field address");
    denied({3, 0x2c, 4, 0x12, 0, 0x2b, 5, 0x28, 0x17, 0, 0, 6, 0x7c, 3, 0, 0, 4, 0x2a},
           signature, 17);
}

void return_substitution() {
    il::ManagedInput signature;
    signature.verify_borrow_return = true;
    signature.bind = signature.bind_signature = bind;
    signature.arguments = {pointer, i32, pointer};
    signature.locals = {i32};
    signature.result = pointer;
    const IL swap{4, 3, 2, 0x28, 0x16, 0, 0, 6, 0x2a};
    const IL alias{2, 3, 2, 0x28, 0x16, 0, 0, 6, 0x2a};
    denied(swap, signature, 3); // Signature alone cannot prove a direct return.
    il::ReturnOrigins callee;
    Index remaining = 4096;
    il::BorrowReview review{[](void* context, const ir::ManagedBinding& call, const il::Decoded& ins,
                               Index base) -> const il::ReturnOrigins* {
        check(ins.operand == 0x06000016 && call.symbol == ins.operand && base == 4, "wrong direct call");
        return static_cast<const il::ReturnOrigins*>(context);
    }, remaining};
    const auto run = [&](const IL& bytes, bool known = true) {
        (void)il::verify({{bytes.data(), static_cast<Index>(bytes.size())}, 3, 1, 3, true, true,
                          known ? &callee : nullptr, nullptr, &signature}, &review);
        return review.origins;
    };
    const auto reject_call = [&](const IL& bytes, Index offset) {
        try {
            (void)run(bytes);
        } catch (const Failure& error) {
            check(error.code == Error::Unsupported && error.il_offset == offset, "wrong borrow refusal");
            return;
        }
        check(false, "invalid direct return proof accepted");
    };
    check(run(swap, false) == il::ReturnOrigins{} && review.missing == 0x06000016 && review.offset == 3,
          "pending dependency produced evidence");
    callee.arguments = callee.null_aliases = 1;
    const auto swapped = run(swap);
    check(!review.missing && swapped.arguments == 4 && swapped.null_aliases == 4, "formal index leaked");
    callee.arguments = 5;
    const auto both = run(swap);
    check(both.arguments == 5 && both.null_aliases == 4, "projection lost its separate null guarantee");
    const auto repeated = run(alias);
    check(repeated.arguments == 1 && repeated.null_aliases == 1, "repeated actual was counted twice");
    reject_call({0x12, 0, 3, 2, 0x28, 0x16, 0, 0, 6, 0x2a}, 4);
    callee.readonly = true;
    reject_call(swap, 3);
    callee = {};
    callee.arguments = 8;
    reject_call(swap, 3);
    callee = {};
    callee.objects = 1;
    reject_call(swap, 3);
    callee = {};
    reject_call(swap, 3);
    remaining = 0;
    try {
        (void)run(swap);
    } catch (const Failure& error) {
        check(error.code == Error::LimitExceeded && error.il_offset == 0, "wrong dependency budget failure");
        return;
    }
    check(false, "borrow review ignored the shared preparation limit");
}

void run() {
    access_and_origins();
    constructors();
    field_addresses();
    return_substitution();
    il::ManagedInput signature;
    signature.verify_borrow_return = true;
    signature.bind = bind;
    signature.arguments = {pointer, i32, pointer};
    signature.result = pointer;
    // First and third arguments meet without depending on the condition.
    const IL choose{3, 0x2c, 3, 2, 0x2b, 1, 4, 0x2a};
    const auto joined = analyze(choose, signature);
    check(joined.arguments == 5 && !joined.readonly, "argument provenance at join");
    signature.argument_facts = {{}, {ir::FactKind::I32, 1}, {}};
    check(analyze(choose, signature).arguments == 5, "cold branch dropped from proof");
    // The untaken path points at the callee's by-value parameter.
    denied({3, 0x2c, 3, 2, 0x2b, 2, 0x0f, 1, 0x2a}, signature, 8);
    signature.argument_facts.clear();
    signature.locals = {i32, pointer};
    denied({0x12, 0, 0x2a}, signature, 2);
    denied({0x12, 0, 0x0b, 7, 0x2a}, signature, 4);
    denied({0x12, 0, 0x2a}, signature, 2, Error::Unsupported, false);
    denied({2, 0x10, 0, 2, 0x2a}, signature, 1); // starg
    denied({2, 0x28, 1, 0, 0, 6, 0x2a}, signature, 1); // unresolved wrapper
    signature.bind_signature = bind;
    signature.returns_borrowed_view = [](void*, const ir::ManagedBinding& call, Index) {
        return call.symbol == 0x06000001;
    };
    check(analyze({2, 0x28, 1, 0, 0, 6, 0x2a}, signature).arguments == 1,
          "certified view did not preserve pointer origin");
    denied({2, 0x28, 2, 0, 0, 6, 0x2a}, signature, 1);
    denied({0x12, 0, 0x28, 1, 0, 0, 6, 0x2a}, signature, 7);
    signature.returns_borrowed_view = nullptr;
    signature.bind_signature = nullptr;
    // The safe exit is processed before the backedge brings a frame address.
    denied({2, 0x0b, 3, 0x2c, 5, 0x12, 0, 0x0b, 0x2b, 0xf8, 7, 0x2a}, signature, 11);
    const IL loop{2, 0x0b, 3, 0x2c, 4, 4, 0x0b, 0x2b, 0xf9, 7, 0x2a};
    check(analyze(loop, signature).arguments == 5, "late valid loop origin dropped");

    signature.arguments = {value, i32, value};
    signature.result = value;
    check(analyze(choose, signature).values == 5, "byref-like value lost embedded owners");
    signature.locals = {value};
    denied({6, 0x2a}, signature, 1);
    signature.result = pointer;
    const IL projected{0x0f, 0, 0x7b, 1, 0, 0, 4, 0x2a};
    denied(projected, signature, 2); // A plain binding lacks a signature proof.
    signature.bind_signature = bind;
    check(analyze(projected, signature).embedded == 1, "embedded pointer via parameter slot");
    check(analyze({2, 0x7b, 1, 0, 0, 4, 0x2a}, signature).embedded == 1,
          "embedded pointer via value copy");
    const IL selected{3, 0x2c, 4, 0x0f, 0, 0x2b, 2, 0x0f, 2, 0x7b, 1, 0, 0, 4, 0x2a};
    check(analyze(selected, signature).embedded == 5, "embedded pointer through join");
    // The local slot may be rebound before the field read.
    const IL rebound{2, 0x0a, 0x12, 0, 4, 0x0a, 0x7b, 1, 0, 0, 4, 0x2a};
    check(analyze(rebound, signature).embedded == 4, "stale local value after rebinding");
    denied({0x12, 0, 0x7b, 1, 0, 0, 4, 0x2a}, signature, 2);
    const IL immutable{0x0f, 0, 0x7b, 2, 0, 0, 4, 0x2a};
    denied(immutable, signature, 7, Error::BadImage);
    signature.result = controlled;
    const auto restricted = analyze(immutable, signature);
    check(restricted.readonly && restricted.embedded == 1, "readonly field upgraded on return");

    // A write to a known by-value slot preserves other field origins, even
    // when the replacement came from a different kind of owner.
    signature.arguments = {value, pointer, i32};
    signature.result = value;
    signature.locals = {value, i32};
    const IL assigned{0x0f, 0, 3, 0x7d, 1, 0, 0, 4, 2, 0x2a};
    const auto aggregate = analyze(assigned, signature);
    check(aggregate.values == 1 && aggregate.arguments == 2, "field update lost another owner");
    denied({0x0f, 0, 0x12, 1, 0x7d, 1, 0, 0, 4, 2, 0x2a}, signature, 4);
    denied({0x0f, 0, 0x0f, 2, 0x7d, 1, 0, 0, 4, 2, 0x2a}, signature, 4);
    denied({0x12, 0, 3, 0x7d, 1, 0, 0, 4, 6, 0x2a}, signature, 3);
    // A single store cannot initialize every possible destination at a join.
    signature.arguments = {value, pointer, value, i32};
    denied({5, 0x2c, 4, 0x0f, 0, 0x2b, 2, 0x0f, 2, 3, 0x7d, 1, 0, 0, 4, 2, 0x2a}, signature, 10);
    signature.arguments = {{Kind::ByRef, 2}, pointer};
    signature.result = pointer;
    check(analyze({2, 0x7b, 1, 0, 0, 4, 0x2a}, signature).indirect == 1, "indirect origin");
    denied({2, 3, 0x7d, 1, 0, 0, 4, 3, 0x2a}, signature, 2);
    denied({2, 0x7b, 2, 0, 0, 4, 0x2a}, signature, 6, Error::BadImage);
    signature.bind_signature = nullptr;
    signature.arguments = {array, i32};
    signature.locals.clear();
    signature.result = pointer;
    const IL element{2, 3, 0x8f, 1, 0, 0, 1, 0x2a};
    check(analyze(element, signature).objects == 1, "array owner");
    check(analyze({2, 0x7c, 1, 0, 0, 4, 0x2a}, signature).objects == 1, "field owner");
    const IL readonly_element{2, 3, 0xfe, 0x1e, 0x8f, 1, 0, 0, 1, 0x2a};
    denied(readonly_element, signature, 9, Error::BadImage);
    signature.result = controlled;
    const auto result = analyze(readonly_element, signature);
    check(result.readonly && result.objects == 1, "read-only array address upgraded");
    signature.arguments = {controlled};
    signature.result = pointer;
    denied({2, 0x2a}, signature, 1, Error::BadImage);
    signature.arguments = {{Kind::ByRef, 4}};
    denied({2, 0x2a}, signature, 1, Error::BadImage);
    signature.arguments.assign(65, pointer);
    denied({2, 0x2a}, signature, 0, Error::LimitExceeded);
}
}  // namespace

int main() {
    try {
        run();
        std::puts("Borrow verification passed");
        return 0;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "Unexpected rejection at %u: %s\n", failure.il_offset, failure.reason);
        return 1;
    }
}
