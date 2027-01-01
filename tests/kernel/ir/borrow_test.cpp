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
    } else if (op == ir::ManagedOp::FieldAddress && token == 0x04000005) {
        binding.owner = value;
        binding.value = value;
        binding.readonly_field = true;
    } else if (op == ir::ManagedOp::FieldAddress && token == 0x04000006) {
        binding.owner = value;
        binding.value = value;
    } else if (op == ir::ManagedOp::LoadField && token == 0x04000007) {
        binding.owner = value;
        binding.value = value;
    } else if (op == ir::ManagedOp::StoreField && token == 0x04000007) {
        binding.owner = value;
        binding.value = value;
    } else if (op == ir::ManagedOp::LoadIndirect && token == 0x02000002) {
        binding.value = value;
    } else if (op == ir::ManagedOp::LoadIndirect && token == 0x02000004) {
        binding.value = {Kind::Value, 4};
    } else if (op == ir::ManagedOp::CastClass && token == 0x02000003) {
        binding.value = array;
    } else if (op == ir::ManagedOp::ElementAddress || op == ir::ManagedOp::FieldAddress) {
        binding.owner = array;
        binding.value = i32;
    } else if (op == ir::ManagedOp::InitObject) {
        binding.value = value;
    } else if (op == ir::ManagedOp::CallVirt && token == 0x06000010) {
        binding.owner = array;
        binding.value = pointer;
    } else if (op == ir::ManagedOp::CallVirt && token == 0x06000020) {
        binding.owner = array;
        binding.value = value;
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
    } else if (op == ir::ManagedOp::Call && token == 0x06000018) {
        binding.parameters = {value, i32};
        binding.value = i32;
    } else if (op == ir::ManagedOp::Call && token == 0x06000019) {
        binding.parameters = {value, {Kind::ByRef, 2}};
        binding.value = i32;
    } else if (op == ir::ManagedOp::Call && token == 0x0600001a) {
        binding.owner = {Kind::Value, 4};
        binding.value = array;
    } else if (op == ir::ManagedOp::Call && token == 0x0600001b) {
        binding.parameters = {array};
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x0600001c) {
        binding.owner = value;
        binding.readonly_receiver = true;
        binding.parameters = {i32};
        binding.value = pointer;
    } else if (op == ir::ManagedOp::Call && token == 0x0600001d) {
        binding.owner = value;
        binding.readonly_receiver = true;
        binding.parameters = {i32};
        binding.value = controlled;
    } else if (op == ir::ManagedOp::Call && token == 0x0600001e) {
        binding.owner = value;
        binding.readonly_receiver = true;
        binding.parameters = {i32};
        binding.value = {Kind::ByRef, 4};
    } else if (op == ir::ManagedOp::NewObject) {
        binding.owner = value;
        binding.value = token == 0x06000003 ? ir::ValueType{} : value;
        binding.constructor = true;
        binding.parameters = {pointer, i32, token == 0x06000004 ? controlled : pointer};
        if (token == 0x06000013 || token == 0x06000014) binding.parameters = {pointer, i32};
        if (token == 0x0600001f) binding.parameters = {array, i32};
    } else {
        binding.parameters = {pointer};
        binding.value = pointer;
    }
    return binding;
}

il::ReturnOrigins analyze(const IL& bytes, const il::ManagedInput& signature, bool initialized = true) {
    const il::VerifyInput input{{bytes.data(), static_cast<Index>(bytes.size())},
        static_cast<Index>(signature.arguments.size()), static_cast<Index>(signature.locals.size()),
        4, initialized, signature.result.kind != Kind::Void, nullptr, nullptr, &signature};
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

void wave14_borrow_rules() {
    auto byref_like = [](void*, Index type) { return type == 2; };

    // A6: empty null-location newobj (zero const or joined with proven pointer)
    // vs non-zero const / local-ref refusal.
    {
        il::ManagedInput sig;
        sig.verify_borrow_return = true;
        sig.bind = sig.bind_signature = bind;
        sig.is_byref_like = byref_like;
        sig.borrow_constructor = [](void*, const ir::ManagedBinding&, Index) { return true; };
        sig.borrow_operation = [](void*, const ir::ManagedBinding& call, Index) {
            if (call.symbol == 0x06000012) return il::BorrowOperation::NullLocation;
            if (call.symbol == 0x06000013) return il::BorrowOperation::ReadonlyAggregate;
            return il::BorrowOperation::Unknown;
        };
        sig.arguments = {pointer, i32, i32};
        sig.locals = {i32};
        sig.result = value;
        // newobj Value(NullLocation(), 0) -> empty_value
        const IL empty_new{0x28, 0x12, 0, 0, 6, 0x16, 0x73, 0x14, 0, 0, 6, 0x2a};
        const auto empty_res = analyze(empty_new, sig);
        check(empty_res.empty_value && !empty_res.null_location && !empty_res.arguments,
              "A6 empty null-location newobj");
        // newobj Value(NullLocation(), 1) -> DENIED
        denied({0x28, 0x12, 0, 0, 6, 0x17, 0x73, 0x14, 0, 0, 6, 0x2a}, sig, 6);
        // newobj Value(ldloca 0, 0) -> DENIED (local never escapes even at length 0)
        denied({0x12, 0, 0x16, 0x73, 0x14, 0, 0, 6, 0x2a}, sig, 3);
        // Unsound join: (cond ? NullLocation() : arg0) with arbitrary unguarded ldarg.2 -> DENIED
        denied({3, 0x2c, 3, 2, 0x2b, 5, 0x28, 0x12, 0, 0, 6, 4, 0x73, 0x14, 0, 0, 6, 0x2a}, sig, 12);
        // Sound Memory<T>::get_Span shape: loc0=NullLocation; loc1=0; if (arg1) { loc0=arg0; loc1=arg2; } newobj(loc0, loc1)
        sig.locals = {pointer, i32};
        const IL mem_span_shape{
            0x28, 0x12, 0, 0, 6, 0x0a,  // loc0 = NullLocation()
            0x16, 0x0b,                  // loc1 = 0
            3, 0x2c, 4,                  // brfalse.s +4 -> skip override
            2, 0x0a,                     // loc0 = arg0
            4, 0x0b,                     // loc1 = arg2
            6, 7, 0x73, 0x14, 0, 0, 6,   // newobj(loc0, loc1)
            0x2a
        };
        const auto mem_res = analyze(mem_span_shape, sig);
        check(mem_res.arguments == 1 && mem_res.empty_value && !mem_res.null_location,
              "A6 Memory<T>::get_Span guarded null-location + caller pointer newobj");

        // Stage 14.2B adversarial regressions (DEFECT-W14-T4-1(b)):
        // UNIT 1B: ldelema first, NullLocation second, non-zero const 10 -> DENIED
        sig.arguments = {array, i32, i32};
        sig.locals = {pointer, i32};
        const IL unit_1b{
            0x03, 0x2c, 0x0a,            // ldarg.1; brfalse.s -> null branch
            0x02, 0x16, 0x8f, 1, 0, 0, 1,// ldarg.0; ldc.i4.0; ldelema int32
            0x0a, 0x2b, 0x06,            // stloc.0; br.s -> join
            0x28, 0x12, 0, 0, 6, 0x0a,   // call NullLocation; stloc.0
            0x06, 0x1f, 0x0a,            // ldloc.0; ldc.i4.s 10
            0x73, 0x14, 0, 0, 6, 0x2a    // newobj; ret
        };
        denied(unit_1b, sig, 22);

        // UNIT 1C: reversed branch order (NullLocation first, ldelema second), const 10 -> DENIED
        const IL unit_1c{
            0x03, 0x2c, 0x08,            // ldarg.1; brfalse.s -> ldelema branch
            0x28, 0x12, 0, 0, 6, 0x0a,   // call NullLocation; stloc.0
            0x2b, 0x08,                  // br.s -> join
            0x02, 0x16, 0x8f, 1, 0, 0, 1,// ldarg.0; ldc.i4.0; ldelema int32
            0x0a,                        // stloc.0
            0x06, 0x1f, 0x0a,            // ldloc.0; ldc.i4.s 10
            0x73, 0x14, 0, 0, 6, 0x2a    // newobj; ret
        };
        denied(unit_1c, sig, 22);

        // UNIT 1D: ldelema vs NullLocation with dynamic ldarg.2 length -> DENIED
        const IL unit_1d{
            0x03, 0x2c, 0x0a,
            0x02, 0x16, 0x8f, 1, 0, 0, 1,
            0x0a, 0x2b, 0x06,
            0x28, 0x12, 0, 0, 6, 0x0a,
            0x06, 0x04,
            0x73, 0x14, 0, 0, 6, 0x2a
        };
        denied(unit_1d, sig, 21);

        // Order-independence proof: sound Memory<T>::get_Span shape in BOTH branch orders
        const IL sound_order_a{
            0x03, 0x2c, 0x0a,
            0x28, 0x12, 0, 0, 6, 0x0a,   // loc0 = NullLocation
            0x16, 0x0b,                  // loc1 = 0
            0x2b, 0x0a,
            0x02, 0x16, 0x8f, 1, 0, 0, 1, 0x0a, // loc0 = ldelema
            0x04, 0x0b,                  // loc1 = arg2
            0x06, 0x07, 0x73, 0x14, 0, 0, 6, 0x2a
        };
        const IL sound_order_b{
            0x03, 0x2c, 0x0c,
            0x02, 0x16, 0x8f, 1, 0, 0, 1, 0x0a, // loc0 = ldelema
            0x04, 0x0b,                  // loc1 = arg2
            0x2b, 0x08,
            0x28, 0x12, 0, 0, 6, 0x0a,   // loc0 = NullLocation
            0x16, 0x0b,                  // loc1 = 0
            0x06, 0x07, 0x73, 0x14, 0, 0, 6, 0x2a
        };
        const auto res_a = analyze(sound_order_a, sig);
        const auto res_b = analyze(sound_order_b, sig);
        check(res_a == res_b && res_a.objects == 1 && res_a.empty_value && !res_a.null_location,
              "A6 order-independent relational null-zero join");

        // Post-join overwrite of loc1 with non-zero constant -> DENIED
        const IL overwrite_after_join{
            0x03, 0x2c, 0x0a,
            0x28, 0x12, 0, 0, 6, 0x0a,
            0x16, 0x0b,
            0x2b, 0x0a,
            0x02, 0x16, 0x8f, 1, 0, 0, 1, 0x0a,
            0x04, 0x0b,
            0x1f, 0x0a, 0x0b,            // loc1 = 10 after join!
            0x06, 0x07, 0x73, 0x14, 0, 0, 6, 0x2a
        };
        denied(overwrite_after_join, sig, 28);

        // Stale stack from_slot after stloc.1 overwrites loc1 with 0 -> DENIED
        const IL stale_stack_from{
            0x04, 0x0b,                  // loc1 = arg2 (dynamic)
            0x28, 0x12, 0, 0, 6,         // push NullLocation
            0x07,                        // push loc1 (non-zero!)
            0x16, 0x0b,                  // loc1 = 0 (must invalidate pushed from_slot!)
            0x73, 0x14, 0, 0, 6, 0x2a
        };
        denied(stale_stack_from, sig, 10);

        // Taking address of length slot via ldloca clears zero guarantee -> DENIED
        const IL addr_taken_len{
            0x28, 0x12, 0, 0, 6, 0x0a,   // loc0 = NullLocation
            0x16, 0x0b,                  // loc1 = 0
            0x12, 0x01, 0x26,            // ldloca.s 1; pop
            0x06, 0x07, 0x73, 0x14, 0, 0, 6, 0x2a
        };
        denied(addr_taken_len, sig, 13);
    }

    // A7: non-escaping ref-struct arg passed to scalar callee vs mutable byref-like param capture,
    // and IndexedRead followed by non-byref-like Ldobj.
    {
        il::ManagedInput sig;
        sig.verify_borrow_return = true;
        sig.bind = sig.bind_signature = bind;
        sig.is_byref_like = byref_like;
        sig.arguments = {value, i32};
        sig.locals = {value};
        sig.result = value;
        // Call scalar helper(arg0, arg1), discard, return arg0
        const IL pass_scalar{2, 3, 0x28, 0x18, 0, 0, 6, 0x26, 2, 0x2a};
        check(analyze(pass_scalar, sig).values == 1, "A7 non-escaping byref-like arg to scalar callee");
        // Call helper(arg0, ldloca 0) where param 1 is mutable ByRef<byref-like> -> DENIED
        denied({2, 0x12, 0, 0x28, 0x19, 0, 0, 6, 0x26, 2, 0x2a}, sig, 3);

        // IndexedRead + Ldobj of non-byref-like struct (type 4)
        sig.borrow_operation = [](void*, const ir::ManagedBinding& call, Index) {
            return call.symbol == 0x0600001e ? il::BorrowOperation::IndexedRead : il::BorrowOperation::Unknown;
        };
        const IL indexed_ldobj{0x0f, 0, 3, 0x28, 0x1e, 0, 0, 6, 0x71, 4, 0, 0, 2, 0x26, 2, 0x2a};
        check(analyze(indexed_ldobj, sig).values == 1, "A7 IndexedRead + non-byref-like Ldobj");
    }

    // A8: copies_constructor_inputs (ldflda + initobj), ctor_body mode, Ldobj on byref-like,
    // ArrayData Ref->ByRef, Castclass, value_instance ByRef return (shallow vs deep readonly),
    // non-byref-like receiver returning Ref, and virtual Callvirt returning byref-like Value.
    {
        const auto accepts = [](const IL& bytes) {
            Index remaining = 1024;
            return il::copies_constructor_inputs(il::decode({bytes.data(), static_cast<Index>(bytes.size())}),
                                                 2, remaining);
        };
        // ldarg.0; ldflda f6; initobj T; ldarg.0; ldarg.1; stfld f1; ret
        check(accepts({2, 0x7c, 6, 0, 0, 4, 0xfe, 0x15, 2, 0, 0, 2, 2, 3, 0x7d, 1, 0, 0, 4, 0x2a}),
              "A8 constructor ldflda+initobj");
        // Leaking ldflda into stfld -> rejected
        check(!accepts({2, 2, 0x7c, 6, 0, 0, 4, 0x7d, 1, 0, 0, 4, 0x2a}),
              "A8 constructor ldflda stored as field");

        // ctor_body mode (result == Void, arg0 == ByRef<value>)
        il::ManagedInput ctor_sig;
        ctor_sig.verify_borrow_return = true;
        ctor_sig.bind = ctor_sig.bind_signature = bind;
        ctor_sig.is_byref_like = byref_like;
        ctor_sig.arguments = {{Kind::ByRef, 2}, pointer};
        ctor_sig.locals = {i32};
        ctor_sig.result = {};
        const IL ctor_ok{2, 3, 0x7d, 1, 0, 0, 4, 0x2a};
        const auto ctor_res = analyze(ctor_ok, ctor_sig);
        check(ctor_res.arguments == 1 && !ctor_res.readonly, "A8 ctor_body shifts parameter bit");
        // ctor_body storing local address -> DENIED
        denied({2, 0x12, 0, 0x7d, 1, 0, 0, 4, 0x2a}, ctor_sig, 3);
        // ctor_body self-capture (ldarg.0; ldarg.0; stfld) -> DENIED
        ctor_sig.arguments = {{Kind::ByRef, 2}, {Kind::ByRef, 2}};
        denied({2, 2, 0x7d, 7, 0, 0, 4, 0x2a}, ctor_sig, 2);

        // Ldobj on byref-like type via caller ByRef and local frame slot
        il::ManagedInput ldobj_sig;
        ldobj_sig.verify_borrow_return = true;
        ldobj_sig.bind = ldobj_sig.bind_signature = bind;
        ldobj_sig.is_byref_like = byref_like;
        ldobj_sig.arguments = {{Kind::ByRef, 2}};
        ldobj_sig.result = value;
        const auto ind_val = analyze({2, 0x71, 2, 0, 0, 2, 0x2a}, ldobj_sig);
        check(ind_val.indirect == 1, "A8 Ldobj byref-like via caller ByRef");
        ldobj_sig.arguments = {value};
        ldobj_sig.locals = {value};
        const auto loc_val = analyze({2, 0x0a, 0x12, 0, 0x71, 2, 0, 0, 2, 0x2a}, ldobj_sig);
        check(loc_val.values == 1, "A8 Ldobj byref-like via frame slot");

        // ArrayData (Ref -> ByRef) + Castclass + non-byref-like value receiver returning Ref
        il::ManagedInput arr_sig;
        arr_sig.verify_borrow_return = true;
        arr_sig.bind = arr_sig.bind_signature = bind;
        arr_sig.is_byref_like = byref_like;
        arr_sig.returns_borrowed_view = [](void*, const ir::ManagedBinding& call, Index) {
            return call.symbol == 0x0600001b;
        };
        arr_sig.arguments = {array};
        arr_sig.result = pointer;
        const IL cast_arr{2, 0x74, 3, 0, 0, 2, 0x28, 0x1b, 0, 0, 6, 0x2a};
        check(analyze(cast_arr, arr_sig).objects == 1, "A8 Castclass + ArrayData Ref->ByRef");
        arr_sig.arguments = {{Kind::ByRef, 4}};
        const IL seg_arr{2, 0x28, 0x1a, 0, 0, 6, 0x28, 0x1b, 0, 0, 6, 0x2a};
        check(analyze(seg_arr, arr_sig).heap_object, "A8 non-byref-like Value getter returning Ref");

        // value_instance ByRef return (shallow readonly container vs deep readonly callee)
        il::ManagedInput enum_sig;
        enum_sig.verify_borrow_return = true;
        enum_sig.bind = enum_sig.bind_signature = bind;
        enum_sig.is_byref_like = byref_like;
        enum_sig.arguments = {{Kind::ByRef, 2}, i32};
        enum_sig.result = pointer;
        il::ReturnOrigins callee_origins{};
        Index review_budget = 4096;
        il::BorrowReview rev{[](void* ctx, const ir::ManagedBinding&, const il::Decoded&, Index)
                                 -> const il::ReturnOrigins* {
            return static_cast<const il::ReturnOrigins*>(ctx);
        }, review_budget};
        // ldarg.0; ldflda f5 (readonly field!); ldarg.1; call 0x0600001c (mutable get_Item); ret
        const IL span_enum_cur{2, 0x7c, 5, 0, 0, 4, 3, 0x28, 0x1c, 0, 0, 6, 0x2a};
        callee_origins = {};
        callee_origins.indirect = 1;
        callee_origins.readonly = false;
        (void)il::verify({{span_enum_cur.data(), static_cast<Index>(span_enum_cur.size())},
                          2, 0, 4, true, true, &callee_origins, nullptr, &enum_sig}, &rev);
        check(rev.origins.indirect == 1 && !rev.origins.readonly,
              "A8 shallow readonly field does not taint mutable Span::get_Item");
        // Deep readonly callee (proof.readonly = true) into mutable return -> DENIED!
        callee_origins.readonly = true;
        try {
            (void)il::verify({{span_enum_cur.data(), static_cast<Index>(span_enum_cur.size())},
                              2, 0, 4, true, true, &callee_origins, nullptr, &enum_sig}, &rev);
            check(false, "deep readonly widened to mutable return");
        } catch (const Failure& f) {
            check(f.code == Error::Unsupported && f.il_offset == 7, "deep readonly denial");
        }
        // Deep readonly callee into readonly return (0x0600001d) -> PASSES!
        enum_sig.result = controlled;
        const IL rospan_enum_cur{2, 0x7c, 5, 0, 0, 4, 3, 0x28, 0x1d, 0, 0, 6, 0x2a};
        (void)il::verify({{rospan_enum_cur.data(), static_cast<Index>(rospan_enum_cur.size())},
                          2, 0, 4, true, true, &callee_origins, nullptr, &enum_sig}, &rev);
        check(rev.origins.indirect == 1 && rev.origins.readonly,
              "A8 ReadOnlySpan::Enumerator::get_Current preserves indirect readonly");

        // Newobj with BorrowReview fallback (non-simple byref-like ctor 0x0600001f)
        il::ManagedInput ctor_rev_sig;
        ctor_rev_sig.verify_borrow_return = true;
        ctor_rev_sig.bind = ctor_rev_sig.bind_signature = bind;
        ctor_rev_sig.is_byref_like = byref_like;
        ctor_rev_sig.arguments = {array, i32};
        ctor_rev_sig.result = value;
        const IL newobj_rev{2, 3, 0x73, 0x1f, 0, 0, 6, 0x2a};
        callee_origins = {};
        callee_origins.objects = 1;
        (void)il::verify({{newobj_rev.data(), static_cast<Index>(newobj_rev.size())},
                          2, 0, 4, true, true, &callee_origins, nullptr, &ctor_rev_sig}, &rev);
        check(rev.origins.objects == 1, "A8 Newobj BorrowReview fallback");

        // Callvirt returning byref-like Value (MemoryManager::GetSpan pattern)
        const IL callvirt_val{2, 0x6f, 0x20, 0, 0, 6, 0x2a};
        denied(callvirt_val, ctor_rev_sig, 1); // Without BorrowReview -> DENIED
        callee_origins = {};
        callee_origins.heap_object = true;
        (void)il::verify({{callvirt_val.data(), static_cast<Index>(callvirt_val.size())},
                          2, 0, 4, true, true, &callee_origins, nullptr, &ctor_rev_sig}, &rev);
        check(rev.origins.heap_object, "A6/A8 Callvirt byref-like value with heap_object proof");
        callee_origins.empty_value = true;
        try {
            (void)il::verify({{callvirt_val.data(), static_cast<Index>(callvirt_val.size())},
                              2, 0, 4, true, true, &callee_origins, nullptr, &ctor_rev_sig}, &rev);
            check(false, "callvirt empty_value accepted");
        } catch (const Failure& f) {
            check(f.code == Error::Unsupported && f.il_offset == 1, "callvirt empty_value denial");
        }
    }
}

void run() {
    access_and_origins();
    constructors();
    field_addresses();
    return_substitution();
    wave14_borrow_rules();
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
