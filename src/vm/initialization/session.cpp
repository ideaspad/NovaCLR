#include "vm/initialization/session.h"

#include "bcl/net10/corelib.h"
#include "interp/arithmetic.h"
#include "metadata/tables.h"

#include <array>
#include <cstring>

namespace novaclr::vm::initialization {
namespace {

constexpr uint32_t max_slots = 32;
constexpr uint32_t max_body_bytes = 4096;
constexpr uint32_t max_elements = 65536;
constexpr uint32_t row_mask = 0xffffff;

}  // namespace

class Session::Verifier {
public:
    Verifier(Session& session, const metadata::Image& image)
        : session_(session), image_(image), tables_(metadata::PeView(image.bytes)) {}

    void build() {
        const auto& reader = session_.reader_;
        current_ = reader.token;
        require(&method(reader.token) == &reader && reader.supported &&
                reader.signature == "i32()", 5, "expected static i32 reader");
        // A single module and a single non-generic initialization domain.
        require(!tables_.count(42), 5, "generic initialization unsupported");
        reject_initializer(1);
        reject_initializer(owner(reader.token & row_mask, 5));
        decode(reader, session_.access_, false);
        decode(*session_.initializer_, session_.body_, true);
    }

private:
    Session& session_;
    const metadata::Image& image_;
    metadata::Tables tables_;
    uint32_t current_ = 0;
    uint32_t offset_ = 0;
    uint32_t field_ = 0;

    void require(bool ok, int32_t status, const char* reason) const {
        if (!ok) {
            throw ir::Error{status, current_, offset_, reason};
        }
    }

    const metadata::Method& method(uint32_t token) const {
        const auto row = token & row_mask;
        require((token >> 24) == 6 && row && row <= image_.methods.size(), 3, "bad MethodDef");
        return image_.methods[row - 1];
    }

    // TypeDef list columns 4 and 5 identify the field and method ranges.
    uint32_t owner(uint32_t row, uint32_t column) const {
        uint32_t lo = 1, hi = tables_.count(2) + 1;
        while (lo + 1 < hi) {
            const auto mid = lo + (hi - lo) / 2;
            if (tables_.get(2, mid, column) <= row) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        return lo;
    }

    const metadata::Method* initializer(uint32_t type) const {
        const uint32_t end = type < tables_.count(2) ? tables_.get(2, type + 1, 5)
                                                    : tables_.count(6) + 1;
        const metadata::Method* result = nullptr;
        for (uint32_t i = tables_.get(2, type, 5); i < end; ++i) {
            const auto& candidate = image_.methods.at(i - 1);
            if (candidate.name == ".cctor") {
                require(!result, 3, "ambiguous initializer");
                result = &candidate;
            }
        }
        return result;
    }

    void reject_initializer(uint32_t type) const {
        require(!initializer(type), 5, "nested type or module initialization unsupported");
    }

    void bind(uint32_t token) {
        const auto row = token & row_mask;
        require((token >> 24) == 4 && row && row <= tables_.count(4), 3, "bad FieldDef");
        const auto signature = tables_.blob(tables_.get(4, row, 2));
        constexpr uint8_t array_signature[]{0x06, 0x1d, 0x08};
        require(tables_.get(4, row, 0) == 0x36 && signature.size == sizeof(array_signature) &&
                !std::memcmp(image_.bytes.data() + signature.offset, array_signature, signature.size),
                5, "expected public static readonly int[]");
        const auto type = owner(row, 4);
        const auto flags = tables_.get(2, type, 0);
        const auto base = tables_.get(2, type, 3);
        require((flags & 0x1001e0) == 0x180 && (base & 3) == 1 &&
                bcl::net10::is_object_ref(tables_, base >> 2, image_.bytes),
                5, "requires explicit initialization of a static class");
        const auto* init = initializer(type);
        constexpr uint8_t signature_void[]{0, 0, 1};
        require(init && (init->flags & 0x1810) == 0x1810 &&
                init->signature_size == sizeof(signature_void) &&
                !std::memcmp(image_.bytes.data() + init->signature_offset,
                             signature_void, sizeof(signature_void)),
                5, "missing or unsupported .cctor");
        session_.initializer_ = init;
        field_ = token;
    }

    void decode(const metadata::Method& fn, Code& code, bool body) {
        current_ = fn.token;
        offset_ = 0;
        require(fn.il_size && fn.il_size <= max_body_bytes && !fn.local_count &&
                !fn.has_sections && !fn.impl_flags, 5, "unsupported initializer body");
        const metadata::ByteReader il(image_.bytes, {fn.il_offset, fn.il_size});
        uint32_t pc = 0, top = 0;
        bool published = false;
        enum Kind { Integer, Array };
        std::array<Kind, max_slots> kinds{};
        auto push = [&](Kind kind) {
            require(top < fn.max_stack && top < max_slots, 3, "stack limit");
            kinds[top++] = kind;
        };
        auto pop = [&](Kind kind) {
            require(top && kinds[top - 1] == kind, 3, "incorrect stack type");
            --top;
        };
        auto word = [&] {
            require(fn.il_size - pc >= 4, 3, "truncated operand");
            const auto value = il.read32(fn.il_offset + pc);
            pc += 4;
            return value;
        };
        auto emit = [&](Op op, uint32_t operand = 0) {
            code.push_back({op, offset_, top, operand});
        };
        while (pc < fn.il_size) {
            offset_ = pc;
            const auto op = il.read8(fn.il_offset + pc++);
            require(!published || op == 0x2a, 5, "operations after static publication");
            if (op >= 0x15 && op <= 0x20) {
                uint32_t value = op - 0x16u;
                if (op == 0x1f) {
                    require(pc < fn.il_size, 3, "truncated short constant");
                    value = il.read8(fn.il_offset + pc++);
                    if (value & 128) {
                        value |= 0xffffff00u;
                    }
                } else if (op == 0x20) {
                    value = word();
                }
                emit(Op::Constant, value);
                push(Integer);
            } else if (op == 0x7e && !body && !field_) {
                bind(word());
                emit(Op::Load);
                push(Array);
            } else if (op == 0x94 && !body) {
                pop(Integer);
                pop(Array);
                emit(Op::Get);
                push(Integer);
            } else if (op == 0x8d && body) {
                const auto type = word();
                require((type >> 24) == 1 && bcl::net10::is_runtime_ref(
                    tables_, type & row_mask, image_.bytes, "System", "Int32"),
                    5, "expected System.Int32 array element");
                pop(Integer);
                emit(Op::NewArray);
                push(Array);
            } else if (op == 0x25 && body) {
                require(top && kinds[top - 1] == Array, 5, "expected array dup");
                emit(Op::Copy);
                push(Array);
            } else if (op == 0x28 && body && session_.scalar_.functions.empty()) {
                const auto& target = method(word());
                require(target.supported, 5, "expected scalar callee");
                session_.scalar_ = ir::compile(image_, target);
                for (const auto& function : session_.scalar_.functions) {
                    reject_initializer(owner(function.method->token & row_mask, 5));
                }
                for (uint32_t i = 0; i < target.parameter_count; ++i) {
                    pop(Integer);
                }
                emit(Op::Call, target.parameter_count);
                push(Integer);
            } else if (op == 0x9e && body) {
                pop(Integer);
                pop(Integer);
                pop(Array);
                emit(Op::Set);
            } else if (op == 0x80 && body) {
                require(word() == field_, 5, "different static field");
                pop(Array);
                emit(Op::Publish);
                published = true;
            } else if (op == 0x2a) {
                if (!body) {
                    pop(Integer);
                }
                require(pc == fn.il_size && !top && field_, 3, "invalid return");
                require(!body || (published && !session_.scalar_.functions.empty()),
                        5, "expected static initialization with one scalar call");
                emit(Op::Return);
                return;
            } else {
                require(false, 5, "unsupported static initialization instruction");
            }
        }
        require(false, 3, "missing return");
    }
};

Session::Session(const metadata::Image& image, const metadata::Method& reader, gc::Heap& heap)
    : heap_(heap), reader_(reader) {
    Verifier(*this, image).build();
}

Session::~Session() {
    if (root_.id) {
        heap_.release(root_);
    }
}

interp::Result Session::ensure(const interp::Options& options) {
    uint64_t steps = 0;
    if (state_ == State::Running) {
        return {8, 0, initializer_, 0, "recursive type initialization", 0};
    }
    if (state_ == State::Cold) {
        state_ = State::Running;
        ++attempts_;
        try {
            cause_ = run(body_, *initializer_, options);
            steps = cause_.steps;
            state_ = cause_.status ? State::Failed : State::Ready;
            if (state_ == State::Failed && root_.id) {
                heap_.release(root_);
                root_ = {};
            }
            if (cause_.status == 6) {
                // Preserve the actual first-fault site across subsequent
                // collections. This is an internal VM record, not a CoreLib
                // exception instance or a fabricated managed object layout.
                const auto record = heap_.allocate(2 * sizeof(int32_t));
                if (record && heap_.write_i32(record, 0, interp::signed_bits(cause_.method->token)) &&
                    heap_.write_i32(record, sizeof(int32_t), interp::signed_bits(cause_.il_offset))) {
                    root_ = heap_.retain(record, gc::RootKind::Exception);
                }
            }
        } catch (...) {
            state_ = State::Failed;
            cause_ = {7, 0, initializer_, 0, "initializer resource failure", 0};
            throw;
        }
    }
    if (state_ == State::Ready) {
        return {0, 0, nullptr, 0, nullptr, steps};
    }
    auto result = cause_;
    result.steps = steps;
    if (result.status == 6) {
        gc::Ref record = 0;
        int32_t token = 0, offset = 0;
        if (!heap_.resolve(root_, record) || !heap_.read_i32(record, 0, token) ||
            !heap_.read_i32(record, sizeof(int32_t), offset) ||
            static_cast<uint32_t>(token) != cause_.method->token ||
            static_cast<uint32_t>(offset) != cause_.il_offset) {
            return {7, 0, initializer_, 0, "exception record unavailable", steps};
        }
        result.reason = "System.TypeInitializationException";
    }
    return result;
}

interp::Result Session::run(const Code& code, const metadata::Method& method,
                            const interp::Options& options) {
    if (!options.max_depth) {
        return {7, 0, &method, 0, "call depth limit", 0};
    }
    // Integer registers never carry references. Every live array slot is
    // mirrored in the frame before any allocation or possible managed call.
    std::array<int32_t, max_slots> ints{};
    std::array<gc::Ref, max_slots> refs{};
    gc::Frame frame(heap_, max_slots);
    const auto set = [&](uint32_t slot, gc::Ref ref) {
        refs[slot] = ref;
        return frame.set(slot, ref);
    };
    uint64_t steps = 0;
    for (const auto& ins : code) {
        const auto fail = [&](int32_t status, const char* reason) {
            return interp::Result{status, 0, &method, ins.offset, reason, steps};
        };
        if (steps >= options.budget) {
            return fail(7, "instruction budget exhausted");
        }
        ++steps;
        const uint32_t slot = ins.slot;
        switch (ins.op) {
        case Op::Constant:
            ints[slot] = interp::signed_bits(ins.operand);
            break;
        case Op::NewArray: {
            const auto length = ints[slot];
            if (length < 0) {
                return fail(6, "System.OverflowException");
            }
            if (static_cast<uint32_t>(length) > max_elements) {
                return fail(7, "array limit");
            }
            const auto ref = heap_.allocate_i32_array(static_cast<size_t>(length));
            if (!ref || !set(slot, ref)) {
                return fail(7, "array allocation failed");
            }
            break;
        }
        case Op::Copy:
            if (!set(slot, refs[slot - 1])) {
                return fail(6, "invalid array reference");
            }
            break;
        case Op::Set:
        case Op::Get: {
            const auto index = static_cast<uint32_t>(ints[slot + 1]);
            uint32_t length = 0;
            if (!heap_.i32_array_length(refs[slot], length) || index >= length) {
                return fail(6, "System.IndexOutOfRangeException");
            }
            const auto offset = index * sizeof(int32_t);
            const bool ok = ins.op == Op::Set
                ? heap_.write_i32(refs[slot], offset, ints[slot + 2])
                : heap_.read_i32(refs[slot], offset, ints[slot]);
            if (!ok || !set(slot, 0)) {
                return fail(6, "invalid array access");
            }
            break;
        }
        case Op::Publish:
            root_ = heap_.retain(refs[slot], gc::RootKind::Static);
            if (!root_.id || !set(slot, 0)) {
                return fail(7, "static root registration failed");
            }
            break;
        case Op::Load:
        case Op::Call: {
            auto nested = options;
            nested.budget -= steps;
            --nested.max_depth;
            auto result = ins.op == Op::Load ? ensure(nested)
                : interp::execute(scalar_, ints.data() + slot, ins.operand, nested);
            steps += result.steps;
            if (result.status) {
                result.steps = steps;
                return result;
            }
            if (ins.op == Op::Load) {
                gc::Ref ref = 0;
                if (!heap_.resolve(root_, ref) || !set(slot, ref)) {
                    return fail(6, "static root unavailable");
                }
            } else {
                ints[slot] = result.value;
            }
            break;
        }
        case Op::Return:
            return {0, &method == initializer_ ? 0 : ints[0], nullptr, 0, nullptr, steps};
        }
    }
    return {6, 0, &method, 0, "verified method fell through", steps};
}

interp::Result Session::read(const interp::Options& options) {
    auto bounded = options;
    if (bounded.max_depth > interp::depth_limit) {
        bounded.max_depth = interp::depth_limit;
    }
    return run(access_, reader_, bounded);
}

}  // namespace novaclr::vm::initialization
