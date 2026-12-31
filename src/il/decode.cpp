#include "decode.h"

#include <utility>

namespace novaclr::il {
namespace {

[[noreturn]] void invalid(std::uint32_t offset, const char* reason) {
    throw Failure{Error::BadImage, reason, unknown_offset, offset};
}

struct Reader {
    Bytes body;
    std::uint32_t position = 0;
    std::uint32_t start = 0;

    std::uint32_t remaining() const {
        return body.size - position;
    }

    // Read at most one word. Never form an unaligned typed pointer.
    std::uint32_t read(std::uint32_t width) {
        if (width > remaining()) {
            invalid(start, "Truncated CIL instruction");
        }
        std::uint32_t value = 0;
        for (std::uint32_t i = 0; i < width; ++i) {
            value |= static_cast<std::uint32_t>(body.data[position++]) << (8 * i);
        }
        return value;
    }

    Code opcode() {
        const auto first = read(1);
        return static_cast<Code>(first == 0xfe ? 0xfe00 | read(1) : first);
    }

    std::uint32_t target(std::uint32_t base, std::uint32_t bits) const {
        // Sign-extend in a wider type, including INT32_MIN, before adding.
        const std::int64_t delta = bits <= INT32_MAX ? bits : bits - INT64_C(0x100000000);
        const std::int64_t result = base + delta;
        if (result < 0 || result >= body.size) {
            invalid(start, "CIL branch outside method");
        }
        return static_cast<std::uint32_t>(result);
    }
};

std::uint32_t extend_byte(std::uint32_t value) {
    return value < 0x80 ? value : value | 0xffffff00u;
}

bool branch(Code code) {
    return (code >= Code::Br && code <= Code::BltUn) || code == Code::Leave;
}

bool memory_access(Code code) {
    return (code >= Code::LdindI1 && code <= Code::StindR8) || code == Code::StindI ||
           code == Code::Ldfld || code == Code::Stfld || code == Code::Ldobj ||
           code == Code::Stobj || code == Code::Cpblk || code == Code::Initblk;
}

bool prefix(Code code) {
    return code == Code::Unaligned || code == Code::Volatile || code == Code::Tail ||
           code == Code::Constrained || code == Code::Readonly || code == Code::No;
}

// ECMA-335 III.2.2. Decoding a request does not authorize skipping any check.
std::uint32_t check_mask(Code code) {
    std::uint32_t mask = 0;
    if (code == Code::Castclass || code == Code::Unbox || code == Code::Ldelema ||
        code == Code::Stelem || code == Code::StelemRef) {
        mask |= 1;
    }
    if (code >= Code::Ldelema && code <= Code::Stelem) {
        mask |= 2 | 4;
    }
    if (code == Code::Ldfld || code == Code::Stfld || code == Code::Callvirt ||
        code == Code::Ldvirtftn) {
        mask |= 4;
    }
    return mask;
}

bool valid_prefix(const Prefix& item, Code code, const Reader& reader) {
    switch (item.code) {
    case Code::Unaligned:
        return (item.operand == 1 || item.operand == 2 || item.operand == 4) &&
               memory_access(code);
    case Code::Volatile:
        return memory_access(code) || code == Code::Ldsfld || code == Code::Stsfld;
    case Code::Tail:
        return (code == Code::Call || code == Code::Calli || code == Code::Callvirt) &&
               reader.remaining() != 0 && reader.body.data[reader.position] == 0x2a;
    case Code::Constrained:
        // .NET extends constrained. to static interface calls and method addresses.
        return code == Code::Callvirt || code == Code::Call || code == Code::Ldftn;
    case Code::Readonly:
        // The binder must also verify that a call names an array Address method.
        return code == Code::Ldelema || code == Code::Call || code == Code::Callvirt;
    case Code::No:
        return item.operand != 0 && (item.operand & ~check_mask(code)) == 0;
    default:
        return false;
    }
}

void read_prefixes(Reader& reader, Decoded& value) {
    for (;;) {
        const auto position = reader.position;
        value.code = reader.opcode();
        if (!prefix(value.code)) {
            return;
        }
        for (const Prefix& prior : value.prefixes) {
            if (prior.code == value.code) {
                invalid(reader.start, "Duplicate CIL prefix");
            }
        }
        std::uint32_t operand = 0;
        if (value.code == Code::Unaligned || value.code == Code::No) {
            operand = reader.read(1);
        } else if (value.code == Code::Constrained) {
            operand = reader.read(4);
        }
        value.prefixes.push_back({value.code, position, operand});
    }
}

void read_switch(Reader& reader, Decoded& value) {
    const auto count = reader.read(4);
    if (count > reader.remaining() / 4) {
        invalid(reader.start, "Truncated CIL switch table");
    }
    // Every case uses the end of the entire table, even the first one.
    const auto base = reader.position + count * 4;
    value.operand = count;
    value.targets.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto displacement = reader.read(4);
        value.targets.push_back(reader.target(base, displacement));
    }
}

// Only contiguous, defined opcode ranges are admitted. Token kinds follow
// from the opcode and are resolved in the defining module by the caller.
bool has_token(Code code) {
    return (code >= Code::Jmp && code <= Code::Calli) ||
           (code >= Code::Callvirt && code <= Code::Isinst) ||
           (code >= Code::Ldfld && code <= Code::Stobj) ||
           (code >= Code::Ldelem && code <= Code::UnboxAny) ||
           code == Code::Unbox || code == Code::Box || code == Code::Newarr ||
           code == Code::Ldelema || code == Code::Refanyval || code == Code::Mkrefany ||
           code == Code::Ldtoken || code == Code::Ldftn || code == Code::Ldvirtftn ||
           code == Code::Initobj || code == Code::Sizeof;
}

bool no_operand(Code code) {
    return code == Code::Nop || code == Code::Break || code == Code::Ldnull ||
           code == Code::Dup || code == Code::Pop || code == Code::Ret ||
           (code >= Code::LdindI1 && code <= Code::ConvU8) ||
           code == Code::ConvRUn || code == Code::Throw ||
           (code >= Code::ConvOvfI1Un && code <= Code::ConvOvfUUn) ||
           code == Code::Ldlen || (code >= Code::LdelemI1 && code <= Code::StelemRef) ||
           (code >= Code::ConvOvfI1 && code <= Code::ConvOvfU8) || code == Code::Ckfinite ||
           (code >= Code::ConvU2 && code <= Code::Endfinally) ||
           code == Code::StindI || code == Code::ConvU ||
           (code >= Code::Arglist && code <= Code::CltUn) ||
           code == Code::Localloc || code == Code::Endfilter || code == Code::Cpblk ||
           code == Code::Initblk || code == Code::Rethrow || code == Code::Refanytype;
}

void read_operand(Reader& reader, Decoded& value) {
    const auto code = value.code;
    const auto raw = static_cast<std::uint32_t>(code);
    if (raw >= 0x02 && raw <= 0x0d) {
        // ldarg.0..3, ldloc.0..3, stloc.0..3
        value.code = raw < 0x06 ? Code::Ldarg : raw < 0x0a ? Code::Ldloc : Code::Stloc;
        value.operand = (raw - 0x02) % 4;
    } else if (raw >= 0x0e && raw <= 0x13) {
        value.code = static_cast<Code>(0xfe09 + (raw - 0x0e));
        value.operand = reader.read(1);
    } else if (code >= Code::Ldarg && code <= Code::Stloc) {
        value.operand = reader.read(2);
    } else if (raw >= 0x15 && raw <= 0x1e) {
        value.code = Code::LdcI4;
        value.operand = raw - 0x16u; // ldc.i4.m1 maps to all ones.
    } else if (raw == 0x1f) {
        value.code = Code::LdcI4;
        value.operand = extend_byte(reader.read(1));
    } else if (code == Code::LdcI4 || code == Code::LdcR4 || has_token(code)) {
        value.operand = reader.read(4);
    } else if (code == Code::LdcI8 || code == Code::LdcR8) {
        value.operand = reader.read(4);
        value.high = reader.read(4);
    } else if ((raw >= 0x2b && raw <= 0x37) || raw == 0xde) {
        value.code = raw == 0xde ? Code::Leave : static_cast<Code>(raw + 0x0d);
        const auto displacement = extend_byte(reader.read(1));
        value.operand = reader.target(reader.position, displacement);
    } else if (branch(code)) {
        const auto displacement = reader.read(4);
        value.operand = reader.target(reader.position, displacement);
    } else if (code == Code::Switch) {
        read_switch(reader, value);
    } else if (!no_operand(code)) {
        invalid(reader.start, "Unknown CIL opcode");
    }
}

}  // namespace

std::vector<Decoded> decode(Bytes il) {
    if (il.size > max_code_bytes) {
        throw Failure{Error::LimitExceeded, "CIL method byte limit exceeded"};
    }
    if (il.data == nullptr || il.size == 0) {
        invalid(0, "Empty CIL method");
    }
    Reader reader{il};
    std::vector<Decoded> result;
    std::vector<std::uint8_t> boundary(il.size);
    while (reader.remaining() != 0) {
        if (result.size() == max_instructions) {
            throw Failure{Error::LimitExceeded, "CIL instruction limit exceeded",
                          unknown_offset, reader.position};
        }
        reader.start = reader.position;
        boundary[reader.start] = 1;
        Decoded value{};
        value.il_offset = reader.start;
        read_prefixes(reader, value);
        read_operand(reader, value);
        value.next_offset = reader.position;
        for (const Prefix& item : value.prefixes) {
            if (!valid_prefix(item, value.code, reader)) {
                invalid(reader.start, "Invalid CIL prefix for instruction");
            }
        }
        result.push_back(std::move(value));
    }
    for (const Decoded& value : result) {
        if (branch(value.code) && !boundary[value.operand]) {
            invalid(value.il_offset, "CIL branch does not target an instruction");
        }
        for (const auto offset : value.targets) {
            if (!boundary[offset]) {
                invalid(value.il_offset, "CIL switch does not target an instruction");
            }
        }
    }
    return result;
}

}  // namespace novaclr::il
