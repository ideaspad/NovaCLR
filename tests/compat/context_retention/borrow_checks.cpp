#include "vm/managed_calls.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/module_index.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
namespace typed = novaclr::vm::typed;
namespace stack = novaclr::ir::stack;

#define CHECK(condition) do { if (!(condition)) throw std::runtime_error(#condition); } while (0)

typed::Image load(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    CHECK(stream);
    std::vector<uint8_t> data{std::istreambuf_iterator<char>(stream), {}};
    CHECK(!data.empty() && data.size() <= UINT32_MAX);
    return novaclr::metadata::parse_image(data.data(), data.size());
}

void exercise(const typed::Image& image, const std::vector<const typed::Image*>& images, std::string_view test) {
    typed::ModuleIndex index;
    const typed::Module module(image);
    const auto method = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& item) {
        return item.type == "ArrayBorrow.Cases" && item.name == test;
    });
    CHECK(method != image.methods.end());
    auto plan = index.compile(image, *method, images);
    auto& body = plan.methods.at(plan.entry);
    const auto reject = [&] {
        try {
            typed::verify(module, plan, body);
        } catch (const novaclr::ir::Error& e) {
            CHECK(e.status == 3 && e.token == body.method->token);
            return;
        }
        throw std::runtime_error("accepted an inconsistent ldelema projection");
    };

    // The same IL body takes both readonly and writable addresses.
    // An altered projection must not grant writes to a covariant slot.
    unsigned readonly_count = 0;
    unsigned writable_count = 0;
    CHECK(body.frame_map);
    for (uint32_t pc = 0; pc < body.code.size(); ++pc) {
        auto& ins = body.code.at(pc);
        if (ins.op != 0x8f) continue;
        if (ins.read_only) ++readonly_count;
        else ++writable_count;
        const auto original = ins.operand;
        const auto* after = body.frame_map->point(pc + 1);
        CHECK(after && after->slots.size() > body.frame_map->layout.stack_begin());
        const auto& result = after->slots.back();
        CHECK(result.type.kind == typed::Kind::StructReferenceAddress);
        CHECK(result.type.token == plan.types.at(original).token);
        CHECK(result.slot.valid() && result.slot.kind == stack::Kind::ByRef);
        CHECK(result.slot.root == stack::Root::Interior && result.slot.lifetime == stack::Lifetime::External);
        CHECK(result.slot.access == (ins.read_only ? stack::Access::ReadOnly : stack::Access::Writable));
        const auto other = std::find_if(body.code.begin(), body.code.end(), [&](const auto& next) {
            return (next.op == 0x8f || next.op == 0x8d) && next.operand != original;
        });
        CHECK(other != body.code.end());
        ins.read_only = !ins.read_only;
        reject();
        ins.read_only = !ins.read_only;
        ins.operand = other->operand;
        reject();
        ins.operand = original;
        auto& binding = plan.types.at(original);
        const auto saved = binding;
        binding = plan.types.at(other->operand);
        reject();
        binding = saved;
    }
    CHECK(readonly_count >= 1 && writable_count >= 2);
    typed::verify(module, plan, body);
    const int32_t input = 5;
    CHECK(typed::execute(plan, &input, 1, 4096, 32) == (input ^ 15));
    std::cout << test << " verified array address tokens, interior roots, readonly prefixes and recovery\n";
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    const auto target = load(argv[1]), runtime = load(argv[2]), core = load(argv[3]);
    exercise(target, {&target, &runtime, &core}, "ReadOnly");
    exercise(target, {&target, &runtime, &core}, "Erased");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
