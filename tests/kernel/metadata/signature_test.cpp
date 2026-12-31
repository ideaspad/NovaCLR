#include "metadata/cli_signature.h"
#include "metadata/cli_tables.h"

#include <cstdio>
#include <vector>

namespace {

using namespace novaclr;
using namespace novaclr::metadata;
using Blob = std::vector<std::uint8_t>;

Bytes view(const Blob& blob) {
    return {blob.data(), static_cast<std::uint32_t>(blob.size())};
}

void expect(bool ok, const char* description) {
    if (!ok) {
        throw description;
    }
}

// Hand-encoded ECMA-335 II.23.2 signatures. Expected structures do not use
// the decoder to construct the inputs. Exercise every strict prefix too.
SignatureTree valid(SignatureKind kind, const Blob& blob) {
    for (std::uint32_t size = 0; size < blob.size(); ++size) {
        try {
            parse_signature({blob.data(), size}, kind);
            throw "Truncated signature accepted";
        } catch (const Failure& failure) {
            expect(failure.code == Error::BadImage, "Wrong error on truncated signature");
        }
    }
    return parse_signature(view(blob), kind);
}

void invalid(SignatureKind kind, const Blob& blob, Error expected = Error::BadImage) {
    try {
        parse_signature(view(blob), kind);
        throw "Invalid signature accepted";
    } catch (const Failure& failure) {
        expect(failure.code == expected, "Wrong signature rejection");
    }
}

void scalar_eligibility() {
    const auto scalar = method_signature(view({0, 2, 8, 8, 8}));
    expect(scalar.is_i32 && scalar.parameter_count == 2, "i32 binary method");
    expect(method_signature(view({0, 0, 8})).is_i32, "i32 no parameters");
    expect(!method_signature(view({0x20, 1, 8, 8})).is_i32, "Instance method");
    expect(!method_signature(view({0x10, 1, 1, 8, 8})).is_i32, "Generic method");
    expect(!method_signature(view({5, 1, 8, 8})).is_i32, "Vararg method");
    expect(!method_signature(view({0, 1, 9, 8})).is_i32, "Unsigned return");
    expect(!method_signature(view({0, 1, 8, 9})).is_i32, "Unsigned argument");
    expect(!method_signature(view({0, 1, 8, 0x10, 8})).is_i32, "Byref argument");
    expect(!method_signature(view({0, 1, 8, 0x20, 5, 8})).is_i32, "Optional custom modifier");
    expect(i32_locals(view({7, 2, 8, 8})) == 2, "Local count");
    try {
        i32_locals(view({7, 1, 0x45, 8}));
        throw "Pinned local accepted by i32 execution";
    } catch (const Failure& failure) {
        expect(failure.code == Error::Unsupported, "Pinned local is structurally valid");
    }
}

void structured_signatures() {
    // A generic method returns !!0 and takes ref !0 and a !0[].
    const auto method = valid(SignatureKind::MethodDef,
                              {0x10, 1, 2, 0x1e, 0, 0x10, 0x13, 0, 0x1d, 0x13, 0});
    expect(method.generic_count == 1 && method.return_type.element == 0x1e &&
           method.parameters.at(0).children.at(0).element == 0x13 &&
           method.parameters.at(1).element == 0x1d, "Generic scope and element type");

    Blob spec = {0x0a, 1, 0x15, 0x11, 0x80, 0x81, 2, 8, 0x12, 4};
    const auto construction = valid(SignatureKind::MethodSpec, spec);
    spec.assign(100, 0);
    const auto& arg = construction.type_arguments.at(0);
    expect(arg.generic_kind == 0x11 && arg.token == 0x01000020 &&
           arg.children.at(1).token == 0x02000001, "Owned generic type and decoded tokens");

    const auto field = valid(SignatureKind::MemberRef, {6, 0x1f, 6, 0x10, 0x20, 5, 8});
    expect(field.kind == SignatureKind::Field && field.return_type.modifiers.at(0).required &&
           field.return_type.modifiers.at(0).token == 0x1b000001 &&
           !field.return_type.children.at(0).modifiers.at(0).required, "Ordered custom modifiers");
    const auto property = valid(SignatureKind::Property, {0x28, 1, 0x10, 8, 9});
    expect(property.return_type.element == 0x10 && property.parameters.at(0).element == 9,
           "Ref-returning indexer");
    const auto locals = valid(SignatureKind::StandAlone, {7, 2, 0x45, 0x10, 8, 0x0f, 0x16});
    expect(locals.kind == SignatureKind::Local && locals.parameters.at(0).pinned,
           "Pinned managed reference");
    const auto call = valid(SignatureKind::MemberRef, {5, 2, 1, 8, 0x41, 9});
    expect(call.sentinel == 1 && call.parameters.size() == 2, "Vararg boundary");
    const auto pointer = valid(SignatureKind::TypeSpec, {0x1b, 9, 1, 1, 0x0f, 1});
    expect(pointer.return_type.calling_convention == 9 &&
           pointer.return_type.children.at(1).element == 0x0f, "Unmanaged function pointer");

    const auto matrix = valid(SignatureKind::TypeSpec, {
        0x14, 8, 5, 2, 10, 11, 5, 0x7f, 1, 0x80, 1, 0xc0, 0, 0, 1, 0x80, 0x80});
    expect(matrix.return_type.rank == 5 && matrix.return_type.sizes.at(1) == 11 &&
           matrix.return_type.lower_bounds == std::vector<std::int32_t>{-1, -64, -8192, -268435456, 64},
           "Signed array bounds across compressed widths");
}

void structural_rejections() {
    invalid(SignatureKind::MethodDef, {});
    invalid(SignatureKind::MethodDef, {0, 0x80, 0, 8});
    invalid(SignatureKind::MethodDef, {0, 0xc0, 0, 0, 0, 8});
    invalid(SignatureKind::MethodDef, {0, 0xe0, 8});
    invalid(SignatureKind::MethodDef, {0, 0, 8, 8});
    invalid(SignatureKind::MethodDef, {0x10, 0, 0, 8});
    invalid(SignatureKind::MethodDef, {0x10, 1, 0, 0x1e, 1});
    invalid(SignatureKind::MethodDef, {0x40, 1, 8, 8});
    invalid(SignatureKind::MethodDef, {5, 1, 8, 0x41, 8});
    invalid(SignatureKind::MethodDef, {0, 1, 8, 1});
    invalid(SignatureKind::MemberRef, {5, 2, 8, 0x41, 8, 0x41, 8});
    invalid(SignatureKind::StandAlone, {6, 8});
    invalid(SignatureKind::MethodSpec, {0x0a, 1, 0x10, 8});
    invalid(SignatureKind::Property, {8, 0, 1});
    invalid(SignatureKind::Local, {7, 0});
    invalid(SignatureKind::Local, {7, 0xc0, 0, 0xff, 0xff});
    invalid(SignatureKind::Local, {7, 1, 0x45, 0x45, 8});
    invalid(SignatureKind::Local, {7, 1, 0x10, 0x10, 8});
    invalid(SignatureKind::Field, {6, 0x0f, 0x10, 8});
    invalid(SignatureKind::Field, {6, 0x12, 7});
    invalid(SignatureKind::Field, {6, 0x11, 1});
    invalid(SignatureKind::TypeSpec, {0x14, 8, 1, 2, 4, 5, 0});
    invalid(SignatureKind::TypeSpec, {0x14, 8, 1, 0, 1, 0x80, 0});
    invalid(SignatureKind::TypeSpec, {0x1d, 0x10, 8});
    invalid(SignatureKind::TypeSpec, {0x15, 0x12, 5, 0});
    invalid(SignatureKind::TypeSpec, {0x1b, 7, 1, 8});
    invalid(SignatureKind::TypeSpec, {0x21});
    invalid(SignatureKind::TypeSpec, {0x14, 8, 33, 0, 0}, Error::LimitExceeded);
    invalid(SignatureKind::MethodDef, {0, 0xc0, 1, 0, 0, 8}, Error::LimitExceeded);
    Blob nested(64, 0x1d);
    nested.push_back(8);
    invalid(SignatureKind::TypeSpec, nested, Error::LimitExceeded);
    nested.erase(nested.begin());
    valid(SignatureKind::TypeSpec, nested);
    Blob functions;
    for (int i = 0; i < 63; ++i) {
        functions.insert(functions.end(), {0x1b, 0, 0});
    }
    functions.push_back(1);
    valid(SignatureKind::TypeSpec, functions);
}

// Minimal II.24 metadata directory, independent of PE offsets. Two
// TypeSpec rows address #Blob indices 1 and 5. The first modifier names
// the second row. The last three bytes are alignment padding.
void modifier_references() {
    const Blob directory = {
        'B','S','J','B', 1,0,1,0, 0,0,0,0, 4,0,0,0, 'v','4',0,0, 0,0,2,0,
        52,0,0,0, 32,0,0,0, '#','~',0,0,
        84,0,0,0, 12,0,0,0, '#','B','l','o','b',0,0,0,
        0,0,0,0, 2,0,0,1, 0,0,0,8, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 2,0,0,0, 1,0,5,0,
        0, 3,0x20,10,8, 3,0x1d,0x1d,8, 0,0,0
    };
    auto check = [](const Blob& bytes) {
        const CliTables tables(view(bytes), 0);
        validate_signatures(tables, view(bytes));
    };
    check(directory);
    auto reject = [&](const Blob& bytes, std::uint32_t offset, std::uint32_t token) {
        try {
            check(bytes);
            throw "Invalid modifier reference accepted";
        } catch (const Failure& failure) {
            expect(failure.code == Error::BadImage && failure.file_offset == offset &&
                   failure.token == token, "Incorrect modifier diagnostic");
        }
    };
    auto changed = directory;
    changed[87] = 6;  // Self-reference.
    reject(changed, 87, 0x1b000001);
    changed[87] = 14;  // No third row.
    reject(changed, 87, 0x1b000001);
    changed = directory;
    changed[90] = 0x1f;
    changed[91] = 6;  // Row two now leads back to row one.
    reject(changed, 91, 0x1b000002);
    check(directory);
}

void modifier_positions_and_locals() {
    // ECMA-335 II.23.2.6 allows PINNED and CustomMod in either order in a
    // local signature, with at most one PINNED and never on TYPEDBYREF.
    const auto pinned_first = valid(SignatureKind::Local, {7, 1, 0x45, 0x20, 5, 0x10, 8});
    expect(pinned_first.parameters.size() == 1 && pinned_first.parameters[0].pinned &&
           pinned_first.parameters[0].modifiers.size() == 1 &&
           !pinned_first.parameters[0].modifiers[0].required &&
           pinned_first.parameters[0].modifiers[0].token == 0x01000001 &&
           pinned_first.parameters[0].element == 0x10 &&
           pinned_first.parameters[0].children.at(0).element == 8,
           "Pinned before custom modifier in local signature");

    const auto interleaved = valid(SignatureKind::Local, {7, 1, 0x20, 5, 0x45, 0x1f, 4, 0x10, 8});
    expect(interleaved.parameters[0].pinned && interleaved.parameters[0].modifiers.size() == 2 &&
           !interleaved.parameters[0].modifiers[0].required &&
           interleaved.parameters[0].modifiers[0].token == 0x01000001 &&
           interleaved.parameters[0].modifiers[1].required &&
           interleaved.parameters[0].modifiers[1].token == 0x02000001,
           "Interleaved modifiers and pinned preserve order");

    invalid(SignatureKind::Local, {7, 1, 0x45, 0x20, 5, 0x45, 8});
    invalid(SignatureKind::Local, {7, 1, 0x45, 0x16});
    invalid(SignatureKind::Local, {7, 1, 0x20, 5, 0x45, 0x16});
    invalid(SignatureKind::MethodDef, {0, 1, 1, 0x45, 8});
    invalid(SignatureKind::Field, {6, 0x45, 8});

    // Preserve exact modifier order and position across return, outer BYREF
    // vs referent, outer PTR vs pointee, SZARRAY element, and FNPTR.
    const auto rich = valid(SignatureKind::MethodDef, {
        0, 4,
        0x1f, 5, 0x01,                                          // modreq(0x01000001) void
        0x1f, 5, 0x20, 4, 0x10, 0x20, 8, 0x08,                  // modreq modopt byref (modopt i4)
        0x20, 9, 0x0f, 0x20, 4, 0x01,                           // modopt ptr (modopt void)
        0x1d, 0x20, 6, 0x08,                                    // szarray (modopt(TypeSpec) i4)
        0x1b, 0, 1, 0x20, 5, 0x01, 0x1f, 9, 0x10, 0x08          // fnptr(modopt void(modreq byref i4))
    });
    expect(rich.return_type.element == 1 && rich.return_type.modifiers.size() == 1 &&
           rich.return_type.modifiers[0].required && rich.return_type.modifiers[0].token == 0x01000001,
           "Return modifier position");
    const auto& byref = rich.parameters.at(0);
    expect(byref.element == 0x10 && byref.modifiers.size() == 2 &&
           byref.modifiers[0].required && byref.modifiers[0].token == 0x01000001 &&
           !byref.modifiers[1].required && byref.modifiers[1].token == 0x02000001 &&
           byref.children.at(0).modifiers.size() == 1 && !byref.children[0].modifiers[0].required &&
           byref.children[0].modifiers[0].token == 0x02000002,
           "Byref outer and referent modifier separation");
    const auto& ptr = rich.parameters.at(1);
    expect(ptr.element == 0x0f && ptr.modifiers.size() == 1 && ptr.modifiers[0].token == 0x01000002 &&
           ptr.children.at(0).element == 1 && ptr.children[0].modifiers.size() == 1 &&
           ptr.children[0].modifiers[0].token == 0x02000001,
           "Pointer outer and pointee modifier separation");
    const auto& arr = rich.parameters.at(2);
    expect(arr.element == 0x1d && arr.modifiers.empty() && arr.children.at(0).modifiers.size() == 1 &&
           arr.children[0].modifiers[0].token == 0x1b000001,
           "Array element TypeSpec modifier");
    const auto& fn = rich.parameters.at(3);
    expect(fn.element == 0x1b && fn.modifiers.empty() && fn.children.size() == 2 &&
           fn.children[0].modifiers.size() == 1 && !fn.children[0].modifiers[0].required &&
           fn.children[1].modifiers.size() == 1 && fn.children[1].modifiers[0].required &&
           fn.children[1].element == 0x10,
           "Function pointer return and parameter modifiers");
    expect(!method_signature(view({0, 0, 0x1f, 5, 8})).is_i32 &&
           !method_signature(view({0, 0, 0x20, 5, 8})).is_i32,
           "Modified return excluded from plain i32 scalar path");
}

}  // namespace

int main() {
    try {
        scalar_eligibility();
        structured_signatures();
        structural_rejections();
        modifier_references();
        modifier_positions_and_locals();
        std::puts("CLI signatures OK");
        return 0;
    } catch (const char* description) {
        std::fprintf(stderr, "%s\n", description);
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "%s\n", failure.reason);
    } catch (...) {
        std::fputs("Unexpected signature test failure\n", stderr);
    }
    return 1;
}
