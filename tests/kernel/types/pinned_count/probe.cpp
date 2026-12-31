#include "loader/framework_input.h"
#include "types/pinned_local.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using U32 = std::uint32_t;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const char* path) {
        std::ifstream in(path, std::ios::binary);
        check(static_cast<bool>(in), path);
        data.assign(std::istreambuf_iterator<char>{in}, {});
    }
    Bytes bytes() const { return {data.data(), static_cast<U32>(data.size())}; }
};

template<class Action>
void reject(Action action) {
    try {
        action();
    } catch (const Failure& failure) {
        if (failure.code == Error::Unsupported && !failure.steps) return;
        throw;
    }
    throw std::runtime_error("unexpected validation grant");
}

void inspect(InstantiationTable& table) {
    const auto entry = [&](const char* name) {
        return table.entry({0, table.scope().image(0).resolve_i32("Pinned.Cases", name, "i32(i32)")});
    };
    for (const auto* name : {"Scalar", "Aggregate"}) {
        const auto id = entry(name);
        const auto signature = declared_locals(table, id);
        const auto& locals = signature.parameters;
        const auto pinned = std::find_if(locals.begin(), locals.end(), [](const auto& item) {
            return item.pinned;
        });
        check(pinned != locals.end() && pinned->element == 0x10 &&
              pinned->children.size() == 1, "expected pinned byref");
        const bool scalar = std::string_view(name) == "Scalar";
        check(pinned->children.front().element == (scalar ? 8 : 0x11), "unexpected referent");
        reject([&] { (void)table.locals(id); });
        if (scalar) {
            check(table.write_local_count(id) == locals.size(), "lost declaration");
        } else {
            reject([&] { (void)table.write_local_count(id); });
        }
        reject([&] { (void)table.locals(id); });
        std::printf("%s count=%zu pinned=%zu executable=0\n", name, locals.size(),
                    static_cast<std::size_t>(pinned - locals.begin()));
    }
    const auto array = entry("PinnedArray");
    reject([&] { (void)table.write_local_count(array); });
    reject([&] { (void)table.locals(array); });
    const auto indirect = entry("Indirect");
    reject([&] { (void)table.write_local_count(indirect); });
    reject([&] { (void)table.locals(indirect); });
    const auto plain = entry("Plain");
    check(table.locals(plain).size() == table.write_local_count(plain), "ordinary locals changed");
}
}

int main() {
    try {
        const File input("Pinned.dll");
        const metadata::CliImage user(input.bytes());
        const loader::FrameworkInput core(File("System.Private.CoreLib.dll").bytes(), "win-x64");
        const loader::FrameworkInput facade(File("System.Runtime.dll").bytes(), "win-x64");
        const BindingScope scope({&user, &core.image(), &facade.image()}, {&core, &facade});
        InstantiationTable table(scope);
        inspect(table);
        return 0;
    } catch (const Failure& f) {
        std::fprintf(stderr, "%s %08x IL_%04x\n", f.reason, f.token, f.il_offset);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
    }
    return 1;
}

