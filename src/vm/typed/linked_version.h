#ifndef NOVACLR_VM_TYPED_LINKED_VERSION_H
#define NOVACLR_VM_TYPED_LINKED_VERSION_H

#include "metadata/member_ref.h"
#include "vm/typed/linked_manifest.h"
#include "vm/typed/numbers.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace novaclr::vm::typed {

class AppDomainState;
class Bytes;
class Chars;
class StringPool;

// Executes original .NET 10.0.14 CoreLib IL for System.Version constructors,
// comparisons, equality, hashing, formatting (ToString/TryFormat) and parsing
// (Parse/TryParse) against the verified CoreLib image.
class LinkedVersion final {
public:
    struct Program;

    struct Failure : ir::Error {
        uint32_t parameter = 0;
        uint32_t message = 0;
        uint32_t actual = 0;
        bool has_actual = false;
        uint32_t arity = 0;
    };

    struct Arg {
        Kind kind = Kind::Void;
        uint32_t bits = 0;
        uint32_t index = 0;
        uint32_t count = 0;
        bool is_version = false;
    };

    struct Result {
        Kind kind = Kind::Void;
        uint32_t bits = 0;
        bool has_out_int = false;
        uint32_t out_int = 0;
        bool has_out_version = false;
        uint32_t out_version = 0;
    };

    static bool candidate(const metadata::MemberIdentity& ref);
    static std::shared_ptr<const Program> prepare(const Module& core);
    static uint32_t object_override_token(const Program& program, std::string_view name);
    static bool standalone_equal(const AppDomainState& domain, uint32_t left, uint32_t right);
    static uint32_t standalone_hash(const AppDomainState& domain, uint32_t id);

    LinkedVersion(std::shared_ptr<const Program> program, uint32_t declaration,
                  Type receiver, Signature signature);

    const Method& target() const;
    const Image& image() const;
    const Signature& signature() const { return signature_; }
    Type receiver() const { return receiver_; }
    bool constructs() const;
    size_t bytes() const;
    size_t program_bytes() const;

    using Resource = std::function<uint32_t(const Module&, uint32_t)>;
    Result execute(AppDomainState& domain, StringPool& strings, Chars& chars, Bytes& bytes,
                   const Arg& receiver, const std::vector<Arg>& args, uint64_t& budget,
                   uint32_t depth, const LinkedManifest::Trace& trace,
                   const Resource& resource) const;

private:
    struct Activation;
    std::shared_ptr<const Program> program_;
    uint32_t entry_ = 0;
    Type receiver_;
    Signature signature_;
};

}  // namespace novaclr::vm::typed

#endif
