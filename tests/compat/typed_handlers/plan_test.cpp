#include "vm/typed/plan.h"

#include "vm/semantics/exceptions.h"
#include "vm/typed/custom_exception.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::vm::typed;

#define CHECK(test) do { if (!(test)) { \
    std::fprintf(stderr, "handlers plan line %d: %s\n", __LINE__, #test); \
    std::exit(EXIT_FAILURE); \
} } while (0)

const Method& entry(const Image& image, std::string_view name) {
    const Method* result = nullptr;
    CHECK(metadata::resolve_method(image, "Cases", name, "i32(i32)", result) == 0 && result);
    return *result;
}

void check_regions() {
    using vm::semantics::Regions;
    using vm::semantics::RegionStatus;
    // Fat handler [300, 310), filter [280, 300), try [0, 280).
    uint8_t bytes[] = {0x41, 28, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 24, 1, 0, 0,
                       44, 1, 0, 0, 10, 0, 0, 0, 24, 1, 0, 0};
    Regions regions;
    CHECK(regions.decode(bytes, sizeof bytes, 310) == RegionStatus::Unsupported);
    CHECK(regions.decode_typed(bytes, sizeof bytes, 310) == RegionStatus::Ok);
    CHECK(regions.clauses().at(0).filter == 280);
    bytes[24] = 44; // filter cannot be empty
    CHECK(regions.decode_typed(bytes, sizeof bytes, 310) == RegionStatus::Malformed);
    CHECK(regions.clauses().at(0).filter == 280);
    bytes[4] = 4;
    bytes[24] = bytes[25] = 0;
    CHECK(regions.decode(bytes, sizeof bytes, 310) == RegionStatus::Unsupported);
    CHECK(regions.decode_typed(bytes, sizeof bytes, 310) == RegionStatus::Ok);
    CHECK(regions.clauses().at(0).fault && !regions.clauses().at(0).catches());
    gc::Heap heap;
    vm::semantics::Unwind legacy(heap);
    CHECK(!legacy.leave({&regions, 0}, 285));
}

void check_custom(const Image& image, uint32_t sealed_base) {
    auto plan = compile(image, entry(image, "CustomOrder"));
    const auto& handlers = plan.methods.at(plan.entry).handlers;
    CHECK(handlers.size() == 4);
    const auto leaf = handlers[0].catch_type;
    const auto other = handlers[1].catch_type;
    const auto root = handlers[2].catch_type;
    const auto any = handlers[3].catch_type;
    CHECK(leaf >> 24 == 2 && other >> 24 == 2 && root >> 24 == 2 && any >> 24 == 1);
    CHECK(plan.types.at(leaf).kind == Kind::Exception);
    Module module(image);
    CHECK(exception_base(module, any) == any);
    CHECK(exception_base(module, leaf) == any);
    CHECK(exception_assignable(module, any, leaf));
    CHECK(exception_assignable(module, root, leaf));
    CHECK(exception_assignable(module, root, other));
    CHECK(!exception_assignable(module, leaf, other));
    CHECK(!exception_assignable(module, leaf, root));
    CHECK(!exception_assignable(module, leaf, any));

    // Even an identically named local class cannot absorb an implicit fault.
    const char* collision = "System.DivideByZeroException";
    plan.exceptions[leaf] = collision;
    CHECK(!catches(plan, leaf, collision));
    CHECK(!catches(plan, leaf, 0, collision));
    CHECK(!catches(plan, leaf, other, collision));
    CHECK(catches(plan, leaf, leaf, collision));
    CHECK(catches(plan, root, leaf, collision));
    CHECK(catches(plan, any, leaf, collision));
    CHECK(!catches(plan, any, 0x02ffffff, collision));
    plan.classes.at(root).base = root;
    CHECK(!catches(plan, root, leaf, collision));
    module.classes.at(root).generic = true;
    CHECK(!exception_base(module, leaf));
    CHECK(!exception_assignable(module, root, leaf));
    module.classes.at(root).generic = false;
    module.classes.at(root).base = sealed_base;
    CHECK(exception_base(module, sealed_base) == sealed_base);
    CHECK(!exception_base(module, leaf));
    CHECK(!exception_assignable(module, any, leaf));
    module.classes.at(root).base = root;
    CHECK(!exception_base(module, leaf));
}

void check(const Image& image) {
    check_regions();
    std::string name = "System.ArgumentOutOfRangeException";
    const auto* qualified = exception_reason(name);
    name.assign(name.size(), 'X');
    CHECK(qualified && std::string_view(qualified) == "System.ArgumentOutOfRangeException");
    CHECK(exception_reason("ArgumentOutOfRangeException") == qualified);
    CHECK(!exception_reason("Other.ArgumentOutOfRangeException"));
    CHECK(!exception_reason("System.UnknownException"));
    CHECK(!exception_reason("System.System.OverflowException"));
    const auto plan = compile(image, entry(image, "Nested"));
    const auto all_sections = compile(image, entry(image, "Sections"));
    CHECK(all_sections.methods.at(all_sections.entry).handlers.size() == 21);
    const auto& nested = plan.methods.at(plan.entry);
    const auto& handlers = nested.handlers;
    CHECK(handlers.size() == 2);
    CHECK(handlers[0].begin == handlers[1].begin);
    CHECK(handlers[0].handler_end <= handlers[1].end);
    CHECK(handlers[1].handler_end < nested.code.size());
    const auto inner = handlers[0].catch_type;
    const auto outer = handlers[1].catch_type;
    CHECK(catches(plan, inner, "System.DivideByZeroException"));
    CHECK(!catches(plan, inner, "System.OverflowException"));
    CHECK(catches(plan, outer, "System.DivideByZeroException"));
    CHECK(catches(plan, outer, "System.OverflowException"));
    CHECK(!catches(plan, outer, "System.NullReferenceException"));
    CHECK(!catches(plan, 0, "System.OverflowException"));

    const auto all = compile(image, entry(image, "CatchAll"));
    const auto any = all.methods.at(all.entry).handlers.at(0).catch_type;
    CHECK(catches(all, any, "System.Exception"));
    CHECK(catches(all, any, "System.ArgumentOutOfRangeException"));
    CHECK(catches(all, any, "System.TypeInitializationException"));
    CHECK(exception_assignable("SystemException", "TypeInitializationException"));
    CHECK(exception_assignable("ArgumentException", "ArgumentOutOfRangeException"));
    CHECK(!exception_assignable("ArgumentException", "TypeInitializationException"));
    CHECK(!catches(all, any, "execution budget"));
    CHECK(!catches(all, any, "Other.OverflowException"));
    CHECK(!catches(all, any, "System.UnknownException"));
    CHECK(!catches(all, any, nullptr));

    const auto cleanup = compile(image, entry(image, "Cleanup"));
    const auto& actions = cleanup.methods.at(cleanup.entry).handlers;
    CHECK(actions.size() == 3);
    CHECK(!actions[0].catch_type && actions[1].catch_type && !actions[2].catch_type);
    CHECK(actions[0].handler_end <= actions[1].end && actions[1].handler_end <= actions[2].end);
    CHECK(cleanup.exceptions.count(0) == 0 && cleanup.types.count(0) == 0);
    CHECK(!catches(cleanup, 0, "System.NullReferenceException"));

    const auto filters = compile(image, entry(image, "FilterOrder"));
    const auto& order = filters.methods.at(filters.entry).handlers;
    CHECK(order.size() == 3 && order[0].filter < order[0].handler);
    CHECK(order[0].handler_end <= order[1].filter && order[1].filter < order[1].handler);
    CHECK(order[2].filter == UINT32_MAX && order[2].catch_type != 0);
    CHECK(!order[0].fault && !order[0].catch_type && !order[1].fault && !order[1].catch_type);

    const auto hierarchy = compile(image, entry(image, "InterfaceHierarchy"));
    const auto& types = hierarchy.methods.at(hierarchy.entry).handlers;
    CHECK(types.size() == 4);
    const char* ambiguous = "System.Runtime.AmbiguousImplementationException";
    CHECK(catches(hierarchy, types[0].catch_type, ambiguous));
    check_custom(image, types[0].catch_type);
    CHECK(!catches(hierarchy, types[3].catch_type, ambiguous));
    CHECK(catches(all, any, ambiguous));
    for (size_t i = 1; i < types.size(); ++i) {
        CHECK(catches(hierarchy, types[i].catch_type, "System.EntryPointNotFoundException"));
    }

    // A bad endpoint in the second clause must not publish the first clause.
    const Module module(image);
    Function invalid = nested;
    invalid.handlers.clear();
    invalid.code.erase(invalid.code.begin() + handlers[1].handler_end);
    try {
        decode_handlers(module, invalid);
        CHECK(false);
    } catch (const ir::Error& e) {
        CHECK(e.status == 3 && e.token == nested.method->token);
        CHECK(e.il_offset == nested.code.at(handlers[1].handler_end).il);
        CHECK(invalid.handlers.empty());
    }
}

void check_chain(const Image& image) {
    const auto plan = compile(image, entry(image, "Sections"));
    const auto& fn = plan.methods.at(plan.entry);
    CHECK(fn.handlers.size() == 2);
    CHECK(!fn.handlers[0].catch_type && fn.handlers[0].filter == UINT32_MAX && !fn.handlers[0].fault);
    CHECK(fn.handlers[1].filter < fn.handlers[1].handler);
    const Module module(image);
    Method shortened = *fn.method;
    Function invalid = fn;
    invalid.method = &shortened;
    invalid.handlers.clear();
    for (size_t length : {size_t{28}, size_t{29}, size_t{56}, size_t{275}}) {
        const auto il_end = shortened.il_offset + shortened.il_size;
        const auto start = il_end + (4 - (il_end & 3)) % 4;
        shortened.body_size = start - shortened.body_offset + length;
        try {
            decode_handlers(module, invalid);
            CHECK(false);
        } catch (const ir::Error& error) {
            CHECK(error.status == 3 && invalid.handlers.empty());
        }
    }
}

Image read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    CHECK(file);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>{file}, {});
    return metadata::parse_image(bytes.data(), bytes.size());
}
}  // namespace

int main(int argc, char** argv) {
    CHECK(argc == 3);
    try {
        check(read_image(argv[1]));
        check_chain(read_image(argv[2]));
    } catch (const novaclr::ir::Error& error) {
        std::fprintf(stderr, "handler verification at %08x IL_%04x: %s\n",
                     error.token, error.il_offset, error.reason);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
