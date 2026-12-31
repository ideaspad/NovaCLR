#include "bcl/net10/managed_services.h"
#include "bcl/net10/span_return.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::bcl::net10;
using namespace novaclr::types;
using namespace novaclr::vm;
using loader::FrameworkInput;
using U32 = std::uint32_t;

#define CHECK(condition) do { if (!(condition)) throw __LINE__; } while (false)

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(input.tellg());
        CHECK(length > 0 && length <= UINT32_MAX);
        data.resize(static_cast<std::size_t>(length));
        input.seekg(0);
        input.read(reinterpret_cast<char*>(data.data()), length);
        CHECK(input.good());
    }
    Bytes bytes() const { return {data.data(), static_cast<U32>(data.size())}; }
};

template<class F>
void rejects(F action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported) return;
        throw;
    }
    throw __LINE__;
}

MethodId caller(InstantiationTable& table, const char* name, U32 token) {
    const auto& app = table.scope().image(0);
    const auto method = app.resolve_i32("Cs14Cases", name, "i32(i32)");
    const auto owner = table.entry({0, method});
    for (const auto& ins : il::decode(app.body(method).il)) {
        if (ins.code == il::Code::Call) {
            const auto target = table.bind_method(owner, ins.operand);
            if (table.method(target).definition == Definition{1, token}) return target;
        }
    }
    throw __LINE__;
}

void run(const std::filesystem::path& file, const std::filesystem::path& fx) {
    const metadata::CliImage app(File(file).bytes());
    const FrameworkInput core(File(fx / "System.Private.CoreLib.dll").bytes(), "win-x64");
    const FrameworkInput runtime(File(fx / "System.Runtime.dll").bytes(), "win-x64");
    const FrameworkInput memory(File(fx / "System.Memory.dll").bytes(), "win-x64");
    const BindingScope scope({&app, &core.image(), &runtime.image(), &memory.image()}, {&core, &runtime, &memory});
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    ManagedHeap heap(table, layouts);
    CallStack stack(2, 12);
    stack.enter({1, 0x06000001, 4, 0}, nullptr, 0);
    ManagedValues values(stack, heap.heap());
    values.push();
    StaticState state;
    const auto text = table.primitive(0x0e), object = table.primitive(0x1c);
    const auto array = heap.allocate(table.szarray(text), 4);
    auto slots = ManagedAccess::elements(heap.heap(), array, 1, 2);
    const auto value = heap.empty_string();
    slots.slice(0, 8).store_reference(value);
    const auto cast = caller(table, "SpreadObjectArray", 0x06001ce2);
    CHECK(borrowed_span_return(table, cast));
    ir::ManagedSite site{};
    site.op = ir::ManagedOp::Call;
    site.count = 1;
    site.binding.service = static_cast<U32>(Service::SpanCovariance);
    site.binding.symbol = table.bind_method(cast, 0x2b0004b6);
    site.binding.parameters = {{ir::Kind::ByRef, text}};
    site.result = site.binding.value = {ir::Kind::ByRef, object};
    CHECK(span_covariance_site(table, cast, site.binding, 7));
    CHECK(!span_covariance_site(table, cast, site.binding, 8));
    auto forged = site.binding;
    forged.parameters.front().type = object;
    CHECK(!span_covariance_site(table, cast, forged, 7));
    values.set_address(0, slots);
    execute_service(site, values, heap, layouts);
    CHECK(values.address(0).size_bytes() == 16 && values.address(0).owner() == array);
    heap.collect(state, values);
    CHECK(values.address(0).slice(0, 8).load_reference() == value);
    rejects([&] { values.address(0).slice(0, 8).store_reference({}); });
    CHECK(slots.slice(0, 8).load_reference() == value);
    values.set_bits(0, 0);
    execute_service(site, values, heap, layouts);
    CHECK(values.is_null(0));
}

}  // namespace

int main(int argc, char** argv) {
    try {
        CHECK(argc == 3);
        run(argv[1], argv[2]);
    } catch (int line) {
        std::fprintf(stderr, "span view check at %d\n", line);
        return 1;
    } catch (const novaclr::Failure& failure) {
        std::fprintf(stderr, "span view %08x IL_%04x, %s\n", failure.token, failure.il_offset, failure.reason);
        return 1;
    }
    std::puts("span view checks passed");
    return 0;
}
