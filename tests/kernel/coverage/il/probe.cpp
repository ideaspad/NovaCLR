#include "il/decode.h"
#include "il/verify.h"
#include "interp/slot_code.h"
#include "interp/slot_machine.h"
#include "metadata/cli_image.h"
#include "prepare/call_plan.h"
#include "runtime/call_driver.h"
#include "types/binding.h"
#include "vm/static_state.h"

#if !defined(_WIN32) || !defined(_M_X64) || defined(_M_ARM64EC)
#error TEST-051 carrier traces require the native Windows x64 candidate
#endif

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace novaclr;
using Buffer = std::vector<std::uint8_t>;
using Index = std::uint32_t;

void require(bool value, const char* message) {
    if (!value) {
        throw std::runtime_error(message);
    }
}

Bytes view(const Buffer& data) {
    return {data.data(), static_cast<Index>(data.size())};
}

Buffer load(const char* path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(input.tellg());
    require(size > 0 && size <= 64 * 1024 * 1024, "unexpected fixture size");
    Buffer bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()), size);
    require(input.good(), "missing fixture");
    return bytes;
}

Index raw(Bytes body, Index at) {
    require(at < body.size, "bad decode position");
    if (body.data[at] != 0xfe) {
        return body.data[at];
    }
    require(body.size - at > 1, "truncated opcode");
    return 0xfe00u | body.data[at + 1];
}

// Preserve raw opcode forms even when short branches, macros and constants
// canonicalize to the same instruction. Prefixes count separately in ECMA.
template<class Record>
void visit(Bytes body, Record record) {
    for (const auto& ins : il::decode(body)) {
        Index at = ins.il_offset;
        for (const auto& p : ins.prefixes) {
            require(p.il_offset == at && raw(body, at) == static_cast<Index>(p.code), "prefix drift");
            record(ins.il_offset, raw(body, at));
            if (p.code == il::Code::Constrained) {
                at += 6;
            } else if (p.code == il::Code::Unaligned || p.code == il::Code::No) {
                at += 3;
            } else {
                at += 2;
            }
        }
        require(at < ins.next_offset, "missing operation");
        record(ins.il_offset, raw(body, at));
    }
}

void framework() {
    // The reference reader supplies the body extent only. NovaCLR derives
    // instruction boundaries and encodings independently.
    std::ifstream stream("framework.bin", std::ios::binary);
    require(stream.good(), "missing framework bodies");
    std::vector<std::uint64_t> counts(65536);
    Index bodies = 0;
    while (stream.peek() != EOF) {
        Index length = 0;
        stream.read(reinterpret_cast<char*>(&length), sizeof(length)); // win-x64 little endian
        require(stream.good() && length > 0 && length <= il::max_code_bytes, "bad framework extent");
        Buffer bytes(length);
        stream.read(reinterpret_cast<char*>(bytes.data()), length);
        require(stream.good(), "short framework read");
        visit(view(bytes), [&](Index, Index value) { ++counts.at(value); });
        ++bodies;
    }
    std::printf("bodies\t%u\n", bodies);
    for (Index i = 0; i < counts.size(); ++i) {
        if (counts[i]) {
            std::printf("decoded\t%u\t%llu\n", i, static_cast<unsigned long long>(counts[i]));
        }
    }
}

struct Events {
    static constexpr Index capacity = 256;
    std::array<Index, capacity> offsets{};
    Index size = 0;

    static void trace(void* user, Index, Index il) noexcept {
        auto& self = *static_cast<Events*>(user);
        if (self.size < capacity) {
            self.offsets[self.size++] = il;
        }
    }
};

Buffer unhex(const std::string& text) {
    require(!text.empty() && text.size() % 2 == 0, "invalid hex");
    Buffer data;
    for (std::size_t i = 0; i < text.size(); i += 2) {
        data.push_back(static_cast<std::uint8_t>(std::stoul(text.substr(i, 2), nullptr, 16)));
    }
    return data;
}

struct CallTrace {
    std::array<std::pair<Index, Index>, Events::capacity> sites{};
    Index length = 0;

    static void append(void* user, Index id, Index, Index at) noexcept {
        auto& trace = *static_cast<CallTrace*>(user);
        if (trace.length < trace.sites.size()) {
            trace.sites[trace.length++] = {id, at};
        }
    }
};

// Preserve two method instances with the same Bump<T> token. Evidence for
// the call and field instructions needs the real resolver and static state.
void closed_calls(const metadata::CliImage& image) {
    const types::BindingScope scope({&image});
    types::InstantiationTable table(scope);
    const auto token = image.resolve_i32("Nova.Tests.KernelCases", "Statics", "i32(i32)");
    const auto plan = prepare::plan_calls(table, table.entry({0, token}));
    vm::StaticState state;
    const auto program = runtime::compile_calls(plan, state);
    for (const auto& method : plan.methods) {
        const auto body = image.body(method.definition.token);
        std::printf("closed\t%u\t%u\t", method.id, method.definition.token);
        for (Index i = 0; i < body.il.size; ++i) {
            std::printf("%02X", static_cast<unsigned>(body.il.data[i]));
        }
        std::putchar('\t');
        for (const auto& ins : method.checked.instructions) {
            std::printf("%u,", ins.il_offset);
        }
        std::putchar('\n');
    }
    const std::int32_t arg = 0;
    for (int iteration = 0; iteration < 2; ++iteration) {
        runtime::CallStatus status{};
        interp::Execution execution{Events::capacity};
        CallTrace trace;
        execution.method_trace = CallTrace::append;
        execution.user = &trace;
        const auto value = runtime::invoke_calls(program, state, &arg, 1, execution, {}, &status);
        require(status.wrote_statics && !status.faulted && trace.length == execution.executed,
                "incomplete call evidence");
        std::printf("invoke\t%d\t", value);
        for (Index i = 0; i < trace.length; ++i) {
            std::printf("%u:%u,", trace.sites[i].first, trace.sites[i].second);
        }
        std::putchar('\n');
    }
}

void run(const metadata::CliImage& kernel, const metadata::CliImage& probe,
         const std::string& name, const std::string& source, const std::vector<std::int32_t>& args) {
    metadata::ScalarBody body{};
    Buffer local;
    Index token = 0;
    if (source == "Probe" || source == "Kernel" || source == "Wrap") {
        const bool two = source == "Probe";
        const auto& dll = two ? probe : kernel;
        token = dll.resolve_i32(two ? "Probe" : "Nova.Tests.KernelCases", source == "Wrap" ? "Wrap" : "Clamp",
                                two ? "i32(i32,i32)" : "i32(i32)");
        body = dll.scalar_body(token);
    } else {
        local = unhex(source);
        body = {view(local), static_cast<Index>(args.size()), 4, 8, true, 0};
    }
    std::printf("case\t%s\t%u\t", name.c_str(), token);
    for (Index i = 0; i < body.il.size; ++i) {
        std::printf("%02X", static_cast<unsigned>(body.il.data[i]));
    }
    std::string decoded;
    std::string checked;
    Events events{};
    const char* stage = "decode";
    try {
        visit(body.il, [&](Index at, Index code) {
            decoded += std::to_string(at) + ":" + std::to_string(code) + ",";
        });
        if (name.rfind("shape_", 0) == 0) {
            std::printf("\t%s\t\t\tshape\t0\n", decoded.c_str());
            return;
        }
        stage = "verify";
        const auto method = il::verify({body.il, body.argument_count, body.local_count,
                                        body.max_stack, body.init_locals});
        for (const auto& ins : method.instructions) {
            checked += std::to_string(ins.il_offset) + ",";
        }
        stage = "encode";
        const auto code = interp::encode(method);
        std::vector<Index> slots(code.slot_count);
        interp::Execution state{Events::capacity};
        state.trace = Events::trace;
        state.user = &events;
        stage = "execute";
        const auto result = interp::execute(code, args.data(), body.argument_count, slots.data(), state);
        require(state.executed == events.size && events.size > 0, "incomplete trace");
        std::printf("\t%s\t%s\t", decoded.c_str(), checked.c_str());
        for (Index i = 0; i < events.size; ++i) {
            std::printf("%u,", events.offsets[i]);
        }
        std::printf("\trun\t%d\n", result);
    } catch (const Failure& f) {
        require(events.size == 0 && (f.code == Error::BadImage || f.code == Error::Unsupported),
                "unexpected rejection or partially executed probe");
        std::printf("\t%s\t%s\t\t%s_%s\t%u\n", decoded.c_str(), checked.c_str(), stage,
                    f.code == Error::BadImage ? "invalid" : "unsupported", f.il_offset);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 3, "expected KernelCases.dll and Probe.dll");
        const novaclr::metadata::CliImage kernel(view(load(argv[1])));
        const novaclr::metadata::CliImage probe(view(load(argv[2])));
        kernel.check_target_x64();
        probe.check_target_x64();
        framework();
        closed_calls(kernel);
        std::ifstream inputs("cases.txt");
        require(inputs.good(), "missing test cases");
        std::string line;
        while (std::getline(inputs, line)) {
            std::istringstream row(line);
            std::string name, source;
            require(static_cast<bool>(row >> name >> source), "bad carrier");
            std::vector<std::int32_t> args;
            std::int32_t value;
            while (row >> value) {
                args.push_back(value);
            }
            run(kernel, probe, name, source, args);
        }
        return 0;
    } catch (const novaclr::Failure& f) {
        std::fprintf(stderr, "IL_%04x: %s\n", f.il_offset, f.reason);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
    }
    return 1;
}
