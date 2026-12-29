#include "vm/managed_calls.h"
#include "vm/typed/array_identity.h"
#include "vm/typed/frame_map.h"
#include "vm/typed/module_index.h"
#include "vm/typed/registered_matrix.h"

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

void handles() {
    for (uint32_t rank = 1; rank <= 32; ++rank) {
        for (const uint32_t element : {0x02000001u, 0x02001001u, 0x02ffffffu}) {
            const auto type = typed::reference_matrix_type(element, rank);
            CHECK(typed::reference_matrix(type) && typed::matrix_type_rank(type) == rank);
            const auto id = typed::matrix_handle(type);
            CHECK(typed::reference_matrix_element(id) == element);
            CHECK(!typed::array_identity(id) && !typed::registered_type(id));
            CHECK(!typed::named_vector_element(id) && !typed::closed_identity(id) && !typed::struct_array_rank(id));
            CHECK(!typed::reference_matrix({typed::Kind::ObjectArray, id}));
        }
    }
    CHECK(!typed::reference_matrix(typed::reference_matrix_type(0x02000000u, 2)));
    CHECK(!typed::reference_matrix(typed::reference_matrix_type(0x01000001u, 2)));
    CHECK(!typed::reference_matrix(typed::reference_matrix_type(0x02000001u, 33)));
    CHECK(!typed::reference_matrix(typed::reference_matrix_type(0x02000001u, 0)));
}

void test(const typed::Image& image, const std::vector<const typed::Image*>& images, std::string_view name,
          typed::ArrayOp expected) {
    typed::ModuleIndex index;
    const typed::Module module(image);
    const auto method = std::find_if(image.methods.begin(), image.methods.end(), [&](const auto& item) {
        return item.type == "ReferenceMatrix.Cases" && item.name == name;
    });
    CHECK(method != image.methods.end());
    auto plan = index.compile(image, *method, images);
    auto& body = plan.methods.at(plan.entry);
    CHECK(body.frame_map);
    const auto reject = [&] {
        try {
            typed::verify(module, plan, body);
        } catch (const novaclr::ir::Error& e) {
            CHECK(e.status == 3 && e.token == body.method->token);
            return;
        }
        throw std::runtime_error("accepted a substituted matrix binding");
    };
    unsigned matched = 0;
    for (uint32_t pc = 0; pc < body.code.size(); ++pc) {
        const auto& ins = body.code.at(pc);
        if (ins.op != 0x28 && ins.op != 0x6f) continue;
        auto& call = plan.calls.at(ins.operand);
        if (call.builtin != typed::Builtin::ArrayExtension || call.id != static_cast<uint32_t>(expected)) continue;
        ++matched;
        CHECK(typed::reference_matrix(call.owner));
        const auto token = typed::reference_matrix_element(call.owner.token);
        const auto rank = typed::matrix_type_rank(call.owner);
        if (expected == typed::ArrayOp::MatrixAddress) {
            const auto* after = body.frame_map->point(pc + 1);
            CHECK(after && after->slots.size() > body.frame_map->layout.stack_begin());
            const auto& result = after->slots.back();
            CHECK(result.type.kind == typed::Kind::StructReferenceAddress && result.type.token == token);
            CHECK(result.slot.valid() && result.slot.kind == stack::Kind::ByRef);
            CHECK(result.slot.root == stack::Root::Interior && result.slot.lifetime == stack::Lifetime::External);
            CHECK(result.slot.access == stack::Access::Writable);
        }
        const auto original = call;
        call.owner = typed::reference_matrix_type(token, rank + 1);
        reject();
        call = original;
        auto& element = expected == typed::ArrayOp::MatrixSet ? call.signature.parameters.back()
                                                              : call.signature.result;
        CHECK(element.token == token);
        element.token = 0;
        reject();
        call = original;
    }
    CHECK(matched);
    typed::verify(module, plan, body);
    const int32_t input = 5;
    CHECK(typed::execute(plan, &input, 1, 4096, 32) == (input ^ 15));
    std::cout << name << " rejected changed matrix rank and element, restored and executed\n";
}
}  // namespace

int main(int argc, char** argv) try {
    CHECK(argc == 4);
    handles();
    const auto target = load(argv[1]), runtime = load(argv[2]), core = load(argv[3]);
    const std::vector<const typed::Image*> images{&target, &runtime, &core};
    test(target, images, "Interior", typed::ArrayOp::MatrixAddress);
    test(target, images, "Dispatch", typed::ArrayOp::MatrixGet);
    test(target, images, "Contract", typed::ArrayOp::MatrixSet);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
