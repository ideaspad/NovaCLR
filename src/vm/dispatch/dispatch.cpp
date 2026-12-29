#include "vm/dispatch/dispatch.h"

#include "interp/execute.h"
#include "metadata/pe.h"
#include "metadata/tables.h"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace novaclr::vm::dispatch {
namespace {

namespace net = bcl::net10;
using metadata::Method;
constexpr uint32_t rid_mask = 0x00ffffff;
constexpr uint32_t type_def = 2;
constexpr uint32_t method_def = 6;

void require(bool ok, uint32_t token, const char* reason, int32_t status = 5) {
    if (!ok) {
        throw ir::Error{status, token, 0, reason};
    }
}

// Each accepted forwarding instruction has a fixed effect. Consume its
// operand once and reject trailing code rather than scanning for a token.
class Body {
public:
    Body(const metadata::Image& image, const Method& method, uint32_t stack)
        : method_(method), reader_(image.bytes, {method.il_offset, method.il_size}) {
        require(!method.has_sections && !method.local_count && method.max_stack >= stack &&
                !(method.impl_flags & 0x27), method.token, "unsupported forwarding body");
    }

    void expect(uint8_t opcode) {
        if (pc_ >= method_.il_size || reader_.read8(method_.il_offset + pc_) != opcode) {
            throw ir::Error{5, method_.token, pc_, "unsupported forwarding instruction"};
        }
        ++pc_;
    }

    uint32_t operand(uint8_t opcode) {
        expect(opcode);
        if (method_.il_size - pc_ < 4) {
            throw ir::Error{3, method_.token, pc_, "truncated dispatch operand"};
        }
        const uint32_t token = reader_.read32(method_.il_offset + pc_);
        pc_ += 4;
        return token;
    }

    void finish() {
        expect(0x2a);
        if (pc_ != method_.il_size) {
            throw ir::Error{5, method_.token, pc_, "unexpected code after ret"};
        }
    }

private:
    const Method& method_;
    metadata::ByteReader reader_;
    uint32_t pc_ = 0;
};

class Module {
public:
    explicit Module(const metadata::Image& image)
        : image_(image), tables_(metadata::PeView(image.bytes)), owners_(image.methods.size()) {
        // Exclude explicit overrides and generic owners until they have slot maps.
        require(!tables_.count(25) && !tables_.count(42), 0, "MethodImpl or generic definitions");
        for (uint32_t type = 1; type <= tables_.count(type_def); ++type) {
            for (uint32_t row = tables_.get(type_def, type, 5); row < end(type, 5); ++row) {
                owners_[row - 1] = type;
                require(image.methods[row - 1].name != ".cctor", image.methods[row - 1].token,
                        "type initializer unsupported");
            }
        }
    }

    const Method& method(uint32_t token) const {
        const uint32_t rid = token & rid_mask;
        require((token >> 24) == method_def && rid && rid <= image_.methods.size(), token,
                "invalid MethodDef", 3);
        return image_.methods[rid - 1];
    }

    uint32_t owner(const Method& method) const {
        return owners_[(method.token & rid_mask) - 1];
    }

    bool signature(const Method& method, std::initializer_list<uint8_t> expected) const {
        return method.signature_size == expected.size() &&
               std::equal(expected.begin(), expected.end(), image_.bytes.data() + method.signature_offset);
    }

    // Verify the receiver position, including its exact compressed TypeDefOrRef.
    bool class_signature(const Method& method, uint32_t type, bool factory) const {
        const auto* data = image_.bytes.data() + method.signature_offset;
        const size_t prefix = factory ? 3 : 4;
        const size_t suffix = factory ? 0 : 1;
        if (method.signature_size <= prefix + suffix || data[0] != 0 ||
            (factory ? data[1] != 0 || data[2] != 0x12 :
                       data[1] != 2 || data[2] != 8 || data[3] != 0x12 ||
                       data[method.signature_size - 1] != 8)) {
            return false;
        }
        const uint32_t coded = type << 2;
        const size_t width = coded < 128 ? 1 : (coded < 16384 ? 2 : 4);
        if (method.signature_size != prefix + width + suffix) {
            return false;
        }
        const uint8_t tag = width == 1 ? 0 : (width == 2 ? 0x80 : 0xc0);
        uint32_t value = data[prefix] ^ tag;
        for (size_t i = 1; i < width; ++i) {
            value = (value << 8) | data[prefix + i];
        }
        return value == coded;
    }

    bool runtime(uint32_t rid, std::string_view name) const {
        return net::is_runtime_ref(tables_, rid, image_.bytes, "System", name);
    }

    bool extends_runtime(uint32_t type, std::string_view name) const {
        const uint32_t base = tables_.get(type_def, type, 3);
        return (base & 3) == 1 && runtime(base >> 2, name);
    }

    const Method& implementation(Kind kind, uint32_t token, const Method& declaration) const {
        const uint32_t type = token & rid_mask;
        require((token >> 24) == type_def && type > 1 && type <= tables_.count(type_def),
                token, "invalid receiver TypeDef", 3);
        const uint32_t declared = owner(declaration);
        check_class(type);
        const uint32_t flags = tables_.get(type_def, declared, 0);
        if (kind == Kind::Interface) {
            require((flags & 0x20) && (declaration.flags & 0x400), declaration.token,
                    "expected abstract interface declaration");
            uint32_t matches = 0;
            for (uint32_t row = 1; row <= tables_.count(9); ++row) {
                if (tables_.get(9, row, 0) == type && tables_.get(9, row, 1) == (declared << 2)) {
                    ++matches;
                }
            }
            require(matches == 1, token, "missing or ambiguous InterfaceImpl", 4);
        } else {
            require(!(flags & 0x20) && (declaration.flags & 0x100), declaration.token,
                    "expected virtual newslot");
            if (type == declared) {
                return declaration;
            }
            require(tables_.get(type_def, type, 3) == (declared << 2) && !(declaration.flags & 0x20),
                    token, "incompatible virtual receiver", 4);
        }
        const Method* found = nullptr;
        for (uint32_t row = tables_.get(type_def, type, 5); row < end(type, 5); ++row) {
            const auto& candidate = image_.methods[row - 1];
            if (candidate.name == declaration.name && signature(candidate, {0x20, 1, 8, 8})) {
                require(!found, candidate.token, "ambiguous dispatch", 4);
                found = &candidate;
            }
        }
        require(found && (found->flags & 0x457) == 0x46, token, "missing public virtual target", 4);
        require(kind == Kind::Interface || !(found->flags & 0x100), token, "newslot is not an override", 4);
        return *found;
    }

private:
    uint32_t end(uint32_t type, size_t column) const {
        if (type == tables_.count(type_def)) {
            return tables_.count(column == 5 ? method_def : 4) + 1;
        }
        return tables_.get(type_def, type + 1, column);
    }

    void check_class(uint32_t type) const {
        // Limit to fieldless concrete classes with at most one local base.
        for (int depth = 0; depth < 2; ++depth) {
            const uint32_t flags = tables_.get(type_def, type, 0);
            require(!(flags & 0x10b8) && (depth == 0 || !(flags & 0x100)) &&
                    tables_.get(type_def, type, 4) == end(type, 4), type,
                    "unsupported receiver layout");
            if (extends_runtime(type, "Object")) {
                return;
            }
            const uint32_t base = tables_.get(type_def, type, 3);
            require((base & 3) == 0 && (base >> 2) > 1, type, "unsupported receiver base");
            type = base >> 2;
        }
        throw ir::Error{5, type, 0, "unsupported inheritance depth"};
    }

    const metadata::Image& image_;
    metadata::Tables tables_;
    std::vector<uint32_t> owners_;
};

void observe_entry(void* state, const Method& method, uint32_t) noexcept {
    auto& result = *static_cast<Result*>(state);
    if (method.token == result.target) {
        ++result.target_entries;
    }
}

}  // namespace

Site Site::bind(const net::CoreLib& core, const metadata::Image& image, Kind kind, uint32_t site_token,
                uint32_t setup, const std::vector<uint32_t>& receiver_types) {
    require(core.active(), site_token, "inactive CoreLib");
    const Module module(image);
    const auto& site = module.method(site_token);
    const bool dynamic = kind == Kind::Virtual || kind == Kind::Interface;
    require((dynamic || kind == Kind::Direct || kind == Kind::Box || kind == Kind::Delegate) &&
            (site.flags & 0x10) && dynamic == !receiver_types.empty() && receiver_types.size() <= 128 &&
            ((kind == Kind::Box || kind == Kind::Delegate) == (setup != 0)),
            site_token, "invalid dispatch request", 2);
    Site result(kind);
    const auto add = [&](uint32_t receiver, uint32_t implementation, uint32_t scalar) {
        const auto& target = module.method(scalar);
        require(target.supported && (target.flags & 7) == 6 && module.signature(target, {0, 1, 8, 8}),
                scalar, "expected public static i32(i32)");
        const auto& root = kind == Kind::Direct ? site : target;
        auto inserted = result.targets_.emplace(receiver, Target{implementation, scalar, ir::compile(image, root)});
        require(inserted.second, receiver, "duplicate receiver", 4);
    };

    Body code(image, site, dynamic || kind == Kind::Delegate ? 2 : 1);
    code.expect(0x02);  // ldarg.0
    if (kind == Kind::Direct) {
        require(module.signature(site, {0, 1, 8, 8}), site_token, "direct signature");
        const uint32_t target = code.operand(0x28);
        code.finish();
        add(0, target, target);
    } else if (kind == Kind::Box) {
        const auto& pack = module.method(setup);
        require((pack.flags & 0x10) && module.signature(pack, {0, 1, 0x1c, 8}) &&
                module.signature(site, {0, 1, 8, 0x1c}), setup, "invalid box signature");
        Body factory(image, pack, 1);
        factory.expect(0x02);
        const uint32_t boxed = factory.operand(0x8c);
        factory.finish();
        const uint32_t unboxed = code.operand(0xa5);
        require(boxed == unboxed && (boxed >> 24) == 1 && module.runtime(boxed & rid_mask, "Int32"),
                site_token, "incompatible box or unbox.any", 4);
        result.boxed_ = core.find_type("System.Int32");
        require(result.boxed_ && result.boxed_->fields.size() == 1 &&
                result.boxed_->fields.front().signature_hex == "0608", boxed, "missing i32 layout");
        const uint32_t target = code.operand(0x28);
        code.finish();
        add(0, target, target);
    } else {
        code.expect(0x03);  // ldarg.1
        const auto& slot = module.method(code.operand(0x6f));
        code.finish();
        const uint32_t declared = module.owner(slot);
        require((slot.flags & 0x57) == 0x46 && module.signature(slot, {0x20, 1, 8, 8}) &&
                module.class_signature(site, declared, false), slot.token, "callvirt signature");
        if (kind == Kind::Delegate) {
            const auto& capture = module.method(setup);
            require(slot.name == "Invoke" && (slot.impl_flags & 3) == 3 &&
                    module.extends_runtime(declared, "MulticastDelegate") &&
                    (capture.flags & 0x10) && module.class_signature(capture, declared, true),
                    setup, "invalid delegate identity");
            Body factory(image, capture, 2);
            factory.expect(0x14);  // ldnull, ldftn, newobj
            factory.expect(0xfe);
            const uint32_t target = factory.operand(0x06);
            const auto& ctor = module.method(factory.operand(0x73));
            factory.finish();
            require(module.owner(ctor) == declared && ctor.name == ".ctor" && (ctor.flags & 0x1817) == 0x1806 &&
                    (ctor.impl_flags & 3) == 3 && module.signature(ctor, {0x20, 2, 1, 0x1c, 0x18}),
                    ctor.token, "delegate constructor mismatch");
            add(0, slot.token, target);
        } else {
            for (uint32_t receiver : receiver_types) {
                const auto& impl = module.implementation(kind, receiver, slot);
                Body forward(image, impl, 1);
                forward.expect(0x03);  // No use of this in a stateless forwarder.
                const uint32_t target = forward.operand(0x28);
                forward.finish();
                add(receiver, impl.token, target);
            }
        }
    }
    return result;
}

Result Site::invoke(gc::Heap& heap, uint32_t receiver_type, int32_t operand, bool collect_while_boxed) const {
    Result result;
    const auto found = targets_.find(receiver_type);
    if (found == targets_.end()) {
        result.status = receiver_type == 0 ? 6 : 4;
        return result;
    }
    const auto& target = found->second;
    result.implementation = target.implementation;
    result.target = target.scalar;
    if (kind_ == Kind::Box) {
        gc::Frame roots(heap, 1);
        const auto ref = heap.allocate(boxed_->size_bytes, boxed_->reference_offsets);
        if (!ref) {
            result.status = 7;
            return result;
        }
        ++result.boxes;
        result.payload_bytes = boxed_->size_bytes;
        const uint32_t offset = boxed_->fields.front().offset_bytes;
        if (!roots.set(0, ref) || !heap.write_i32(ref, offset, operand) ||
            (collect_while_boxed && !heap.collect()) || !heap.read_i32(ref, offset, operand)) {
            result.status = 6;
            return result;
        }
    }
    interp::Options options;
    options.user = &result;
    options.on_enter = observe_entry;
    const auto run = interp::execute(target.program, &operand, 1, options);
    result.status = run.status;
    result.value = run.value;
    return result;
}

}  // namespace novaclr::vm::dispatch
