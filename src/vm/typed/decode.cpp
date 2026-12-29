#include "vm/typed/plan.h"

#include <cstdint>
#include <vector>

namespace novaclr::vm::typed {
namespace {

constexpr uint32_t max_il_bytes = 1024 * 1024;
constexpr uint32_t no_instruction = UINT32_MAX;

bool branch(uint32_t op) noexcept {
    return (op >= 0x2b && op <= 0x44) || op == 0xdd || op == 0xde;
}

bool unaligned_target(uint32_t op) noexcept {
    return (op >= 0x46 && op <= 0x57) || op == 0xdf || op == 0x71 || op == 0x81 ||
           op == 0x7b || op == 0x7d || op == 0xfe17 || op == 0xfe18;
}

bool no_operand(uint32_t op) noexcept {
    return op == 0x00 || op == 0x14 || op == 0x25 || op == 0x26 || op == 0x2a ||
           (op >= 0x46 && op <= 0x6e) || op == 0x76 || op == 0x7a ||
           (op >= 0x82 && op <= 0x8b) || op == 0x8e || (op >= 0x90 && op <= 0xa2) ||
           (op >= 0xb3 && op <= 0xba) || op == 0xc3 ||
           (op >= 0xd1 && op <= 0xdc) || op == 0xdf || op == 0xe0 ||
           (op >= 0xfe00 && op <= 0xfe05) || op == 0xfe0f || op == 0xfe11 ||
           op == 0xfe17 || op == 0xfe18 || op == 0xfe1a || op == 0xfe1d;
}

enum class Reference { Type, Method, Field, Handle, String, StandAloneSig };

class Decoder {
public:
    Decoder(const Image& image, const metadata::Tables& tables, const Method& method)
        : image_(image), tables_(tables), method_(method) {}

    std::vector<Instruction> run() {
        const auto& bytes = image_.bytes;
        if (!method_.il_size) {
            reject(method_.rva ? 3 : 5, "missing managed IL body");
        }
        if (method_.il_offset > bytes.size() || method_.il_size > bytes.size() - method_.il_offset) {
            reject(3, "invalid method IL range");
        }
        if (method_.il_size > max_il_bytes) {
            reject(7, "typed method IL limit");
        }
        std::vector<Instruction> code;
        std::vector<uint32_t> starts(method_.il_size, no_instruction);
        while (pc_ < method_.il_size) {
            start_ = pc_;
            starts[start_] = static_cast<uint32_t>(code.size());
            code.push_back(next());
        }
        // Do not permit an edge into an operand or the second opcode byte,
        // even when the source instruction is unreachable from the entry.
        const auto resolve = [&](uint32_t offset) {
            if (starts[offset] == no_instruction) {
                reject(3, "branch target is not an instruction boundary");
            }
            return starts[offset];
        };
        for (auto& ins : code) {
            start_ = ins.il;
            if (branch(ins.op)) {
                ins.target = resolve(ins.target);
            }
            for (auto& target : ins.targets) {
                target = resolve(target);
            }
        }
        return code;
    }

private:
    const Image& image_;
    const metadata::Tables& tables_;
    const Method& method_;
    uint32_t start_ = 0;
    uint32_t pc_ = 0;

    [[noreturn]] void reject(int32_t status, const char* reason) const {
        fail(method_.token, start_, status, reason);
    }

    void require(uint32_t width) const {
        if (width > method_.il_size - pc_) {
            reject(3, "truncated IL opcode or operand");
        }
    }

    uint32_t read(uint32_t width) {
        require(width);
        uint32_t bits = 0;
        for (uint32_t i = 0; i < width; ++i) {
            bits |= static_cast<uint32_t>(image_.bytes[method_.il_offset + pc_++]) << (i * 8);
        }
        return bits;
    }

    uint32_t signed_byte() {
        const uint32_t bits = read(1);
        return bits < 128 ? bits : bits | 0xffffff00u;
    }

    uint32_t relative(uint32_t base, uint32_t delta) const {
        const int64_t shift = delta <= INT32_MAX ? delta : int64_t{delta} - (int64_t{1} << 32);
        const int64_t offset = int64_t{base} + shift;
        if (offset < 0 || static_cast<uint64_t>(offset) >= method_.il_size) {
            reject(3, "branch outside method IL");
        }
        return static_cast<uint32_t>(offset);
    }

    void variable(Instruction& ins, bool local) const {
        const uint64_t arguments = uint64_t{method_.parameter_count} + ((method_.flags & 0x10) == 0);
        if (ins.operand >= (local ? method_.local_count : arguments)) {
            reject(3, local ? "invalid local index" : "invalid argument index");
        }
    }

    uint32_t reference(Reference expected) {
        const auto token = read(4);
        const auto table = token >> 24;
        const auto row = token & 0xffffffu;
        if (expected == Reference::String) {
            // The binding pass checks the #US heap and UTF-16 payload.
            if (table != 0x70 || !row) {
                reject(3, "invalid user string token");
            }
            return token;
        }
        const bool type = table == 1 || table == 2 || table == 27;
        const bool method = table == 6 || table == 10 || table == 43;
        const bool field = table == 4 || table == 10;
        const bool valid = (expected == Reference::Type && type) ||
                           (expected == Reference::Method && method) ||
                           (expected == Reference::Field && field) ||
                           (expected == Reference::StandAloneSig && table == 0x11) ||
                           (expected == Reference::Handle && (type || method || field));
        // MemberRef can denote a method or field. Binding checks the exact
        // signature and owner once all instruction boundaries are known.
        if (!valid || !row || row > tables_.count(table)) {
            reject(3, "invalid IL metadata operand");
        }
        return token;
    }

    [[noreturn]] void unsupported(uint32_t op) const {
        // A well-formed instruction outside the typed subset differs from a
        // reserved opcode or a truncated operand, including a dangling prefix.
        switch (op) {
        case 0x27: require(4); break;
        case 0xfe19: require(2); break; // prefix, byte and next opcode
        case 0x01: break;
        default:
            reject(3, "invalid IL opcode");
        }
        reject(5, "unsupported typed IL opcode");
    }

    uint32_t opcode() {
        const auto first = read(1);
        return first == 0xfe ? 0xfe00u | read(1) : first;
    }

    void memory_prefixes(Instruction& ins) {
        // Either order is legal. Reject repetitions before consuming another
        // operand, so this loop can read at most two prefixes.
        while (ins.op == 0xfe12 || ins.op == 0xfe13) {
            if (ins.op == 0xfe12) {
                if (ins.alignment) {
                    reject(3, "duplicate unaligned prefix");
                }
                const auto alignment = read(1);
                if (alignment != 1 && alignment != 2 && alignment != 4) {
                    reject(3, "invalid unaligned operand");
                }
                ins.alignment = static_cast<uint8_t>(alignment);
            } else {
                if (ins.is_volatile) {
                    reject(3, "duplicate volatile prefix");
                }
                ins.is_volatile = true;
            }
            ins.op = opcode();
        }
        // Only volatile. may also modify a static field access.
        const bool static_field = ins.op == 0x7e || ins.op == 0x80;
        if (!unaligned_target(ins.op) && !(static_field && !ins.alignment)) {
            reject(3, "invalid memory prefix target");
        }
    }

    Instruction next() {
        Instruction ins;
        ins.il = start_;
        ins.op = opcode();
        // Branch and EH boundaries name the prefix, not the modified opcode.
        if (ins.op == 0xfe14) {
            ins.tail = true;
            ins.op = opcode();
            if (ins.op != 0x28 && ins.op != 0x29 && ins.op != 0x6f) {
                reject(3, "invalid tail prefix target");
            }
        } else if (ins.op == 0xfe16) {
            ins.constraint = reference(Reference::Type);
            ins.op = opcode();
            if (ins.op == 0xfe06) {
                reference(Reference::Method);
                reject(5, "unsupported constrained static dispatch");
            }
            if (ins.op != 0x6f && ins.op != 0x28) {
                reject(3, "invalid constrained prefix target");
            }
        } else if (ins.op == 0xfe1e) {
            ins.read_only = true;
            ins.op = opcode();
            if (ins.op != 0x8f) {
                reject(3, "invalid readonly prefix target");
            }
        } else if (ins.op == 0xfe12 || ins.op == 0xfe13) {
            memory_prefixes(ins);
        }
        const auto op = ins.op;
        if (no_operand(op)) {
            return ins;
        }
        if (op >= 0x02 && op <= 0x0d) {
            ins.operand = (op - 2) % 4;
            variable(ins, op >= 0x06);
        } else if (op >= 0x0e && op <= 0x13) {
            ins.operand = read(1);
            variable(ins, op >= 0x11);
        } else if (op >= 0xfe09 && op <= 0xfe0e) {
            ins.operand = read(2);
            variable(ins, op >= 0xfe0c);
        } else if (op >= 0x15 && op <= 0x1e) {
            ins.operand = op - 0x16u;
        } else if (op == 0x1f || op == 0x20) {
            ins.operand = op == 0x1f ? signed_byte() : read(4);
        } else if (op >= 0x21 && op <= 0x23) {
            // Preserve the exact literal, including signed zero and NaN payloads.
            ins.wide = read(4);
            if (op != 0x22) {
                ins.wide |= uint64_t{read(4)} << 32;
            }
        } else if (branch(op)) {
            const bool short_form = (op >= 0x2b && op <= 0x37) || op == 0xde;
            ins.operand = short_form ? signed_byte() : read(4);
            ins.target = relative(pc_, ins.operand);
        } else if (op == 0x45) {
            ins.operand = read(4);
            if (ins.operand > (method_.il_size - pc_) / 4) {
                reject(3, "truncated switch table");
            }
            // Every displacement is relative to the end of the entire table.
            const uint32_t base = pc_ + 4 * ins.operand;
            ins.targets.reserve(ins.operand);
            for (uint32_t i = 0; i < ins.operand; ++i) {
                ins.targets.push_back(relative(base, read(4)));
            }
        } else if (op == 0x28 || op == 0x6f || op == 0x73 || op == 0xfe06 || op == 0xfe07) {
            ins.operand = reference(Reference::Method);
        } else if (op == 0x29) {
            ins.operand = reference(Reference::StandAloneSig);
        } else if (op >= 0x7b && op <= 0x80) {
            ins.operand = reference(Reference::Field);
        } else if (op == 0x70 || op == 0x71 || op == 0x74 || op == 0x75 || op == 0x79 || op == 0x81 ||
                   op == 0x8c || op == 0x8d || op == 0x8f || (op >= 0xa3 && op <= 0xa5) ||
                   op == 0xc2 || op == 0xc6 || op == 0xfe15 || op == 0xfe1c) {
            ins.operand = reference(Reference::Type);
        } else if (op == 0x72) {
            ins.operand = reference(Reference::String);
        } else if (op == 0xd0) {
            ins.operand = reference(Reference::Handle);
        } else {
            unsupported(op);
        }
        if (ins.tail) {
            // Keep ret as a separate instruction and a valid branch target.
            require(1);
            if (image_.bytes[method_.il_offset + pc_] != 0x2a) {
                reject(3, "tail call must be followed by ret");
            }
        }
        return ins;
    }
};

}  // namespace

void decode(const Module& module, Function& function) {
    decode(module.image, module.tables, function);
}

// A checked IL body may need only the source image and metadata bounds,
// e.g. before the declaring module has a complete typed class graph.
void decode(const Image& image, const metadata::Tables& tables, Function& function) {
    if (!function.method) {
        fail(0, 0, 2, "missing method");
    }
    function.code = Decoder(image, tables, *function.method).run();
}

}  // namespace novaclr::vm::typed
