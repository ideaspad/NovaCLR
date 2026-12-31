#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "interp/slot_machine.h"
#include "loader/framework_input.h"
#include "metadata/string_literal.h"
#include "prepare/managed_plan.h"
#include "runtime/call_driver.h"
#include "vm/managed_heap.h"
#include "vm/managed_values.h"
#include "vm/static_state.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
using namespace novaclr;
using metadata::CliImage;
using U32 = std::uint32_t;
using Buffer = std::vector<std::uint8_t>;

void check(bool result, const char* problem) {
    if (!result) {
        throw problem;
    }
}

template<class Attempt>
void reject(Error code, Attempt attempt) {
    try {
        attempt();
    } catch (const Failure& failure) {
        if (failure.code == code) {
            return;
        }
        throw;
    }
    throw "Expected rejection";
}

Buffer read(const char* path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    check(size > 0 && size <= UINT32_MAX, "Fixture unavailable");
    Buffer bytes(static_cast<std::size_t>(size));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(bytes.data()), size);
    check(file.good(), "Fixture read failed");
    return bytes;
}

Bytes view(const Buffer& bytes) {
    return {bytes.data(), static_cast<U32>(bytes.size())};
}

U32 literal(const CliImage& input, const char* name) {
    const auto token = input.resolve_i32("Nova.Tests.LiteralCases", name, "i32(i32)");
    for (const auto& ins : il::decode(input.body(token).il)) {
        if (ins.code == il::Code::Ldstr) {
            return ins.operand;
        }
    }
    throw "Missing literal";
}

void malformed(const CliImage& source, U32 token, const loader::FrameworkInput& core,
               const loader::FrameworkInput& facade) {
    const auto value = metadata::string_literal(source, token);
    const auto base = source.file();
    const auto begin = value.data - base.data;
    Buffer bytes(base.data, base.data + base.size);
    auto& flag = bytes[begin + value.size];
    flag ^= 1;
    const CliImage corrupted(view(bytes));
    try {
        metadata::string_literal(corrupted, token);
        throw "Corrupt #US flag accepted";
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.token == token &&
              failure.file_offset == begin - 1, "Bad flag lost location");
    }
    const types::BindingScope invalid({&corrupted, &core.image(), &facade.image()}, {&core, &facade});
    types::InstantiationTable table(invalid);
    const auto method = corrupted.resolve_i32("Nova.Tests.LiteralCases", "Shared", "i32(i32)");
    try {
        prepare::plan_managed(table, table.entry({0, method}));
        throw "Invalid literal reached executable plan";
    } catch (const Failure& failure) {
        check(failure.code == Error::BadImage && failure.token == method && failure.image_index == 0 &&
              !failure.il_offset && failure.file_offset == begin - 1, "Lost bad ldstr instruction location");
    }
    flag ^= 1;
    // A two-byte prefix with an excessively large payload length.
    bytes[begin - 1] = 0xbf;
    bytes[begin] = 0xff;
    reject(Error::BadImage, [&] {
        const CliImage damaged(view(bytes));
        metadata::string_literal(damaged, token);
    });
}

void run(const types::BindingScope& scope) {
    const auto& source = scope.image(0);
    const auto& mirror = scope.image(1);
    types::InstantiationTable instances(scope);
    types::LayoutTable layouts(instances);
    vm::ManagedHeap managed(instances, layouts);
    auto& heap = managed.heap();
    const auto first = literal(source, "First");
    const auto shared = literal(source, "Shared");
    reject(Error::BadImage, [&] { managed.literal(0, 0x70000000); });
    reject(Error::BadImage, [&] { managed.literal(0, 0x70ffffff); });
    reject(Error::BadImage, [&] { managed.literal(0, first ^ 0x10000000); });
    check(heap.live_objects() == 0, "Malformed input allocated a string");

    check(first == literal(mirror, "First"), "Fixture must have a cross-image token collision");
    const auto a = managed.literal(0, first);
    const auto b = managed.literal(1, first);
    check(a != b && managed.literal(0, first) == a, "Interning used a bare token");
    const auto object = managed.literal(0, shared);
    check(object == managed.literal(1, literal(mirror, "Shared")), "Equal literal failed to intern");
    check(object == managed.literal(0, literal(source, "ThrowMessage")), "Exception string identity");
    check(object != managed.literal(0, literal(source, "Different")), "String normalized or truncated");
    check(managed.type_id(object) == instances.core_type("String"), "Wrong closed string identity");
    const auto data = heap.data(object);
    const std::uint8_t expected[] = {5, 0, 0, 0, 'a', 0, 0, 0, 0x2d, 0x4e, 0, 0xd8, '!', 0, 0, 0};
    check(heap.string_length(object) == 5 && data.size == sizeof(expected) &&
          std::memcmp(data.data, expected, data.size) == 0, "UTF16 payload, length or terminator");
    reject(Error::Unsupported, [&] { heap.write_bytes(object, 4, expected, 2); });
    const auto empty = managed.empty_string();
    check(empty == managed.literal(0, literal(source, "Empty")) && heap.string_length(empty) == 0 &&
          heap.data(empty).size == 6 && !heap.data(empty).data[4] && !heap.data(empty).data[5],
          "Empty literal and bootstrap object disagree");
    check(heap.string_length(managed.literal(0, literal(source, "Long"))) == 64, "Long prefix");
    vm::StaticState statics;
    vm::CallStack stack(4, 16);
    vm::ManagedValues values(stack, heap);
    const auto unreachable = managed.allocate(instances.core_type("Object"));
    const auto collection = managed.collect(statics, values);
    check(collection.objects_marked == 6 && collection.roots == 6 && !heap.alive(unreachable) &&
          heap.alive(object) && managed.literal(0, shared) == object, "Literal was not an exact root");

    // The failed publication must leave no placeholder root. After collecting
    // the one unreachable object the same request can succeed.
    vm::ManagedHeap limited(instances, layouts, 4096, 1);
    vm::ManagedValues fresh(stack, limited.heap());
    limited.allocate(instances.core_type("Object"));
    reject(Error::LimitExceeded, [&] { limited.literal(0, shared); });
    const auto gone = limited.collect(statics, fresh);
    check(gone.roots == 0 && gone.objects_freed == 1, "Failed allocation left a root");
    const auto recovered = limited.literal(0, shared);
    check(recovered != object && limited.heap().alive(recovered), "Failed retry or cross-heap reuse");
}

struct Calls {
    struct Event {
        U32 method;
        U32 il_offset;
        unsigned Calls::*counter;
    };
    std::vector<Event> events;
    unsigned core_constructors = 0;
    unsigned user_constructors = 0;
    unsigned code = 0;
    unsigned message = 0;
    unsigned hresult = 0;
    unsigned parameter = 0;

    // Index the real definitions and field operands ahead of execution.
    // The trace hook itself cannot bind, allocate, throw or observe heap state.
    Calls(types::InstantiationTable& instances, const prepare::CallPlan& plan) {
        const auto& scope = instances.scope();
        const auto core = *scope.core_library();
        const auto exception = instances.core_type("Exception");
        const auto argument = instances.core_type("ArgumentException");
        for (const auto& method : plan.methods) {
            const auto def = method.definition;
            const auto& image = scope.image(def.image);
            if (image.method(def.token).name == ".ctor") {
                events.push_back({method.id, 0, def.image == core ? &Calls::core_constructors
                                                                 : &Calls::user_constructors});
            }
            for (const auto& site : method.checked.sites) {
                if (site.op != ir::ManagedOp::StoreField) {
                    continue;
                }
                const auto& field = instances.field(site.binding.symbol);
                if (field.definition.image != core) {
                    continue;
                }
                const auto& tables = scope.image(core).tables();
                const auto name = tables.string(tables.column(field.definition.token, 1));
                if (field.owner == exception && name == "_xcode") {
                    events.push_back({method.id, site.il_offset, &Calls::code});
                } else if (field.owner == exception && name == "_HResult") {
                    events.push_back({method.id, site.il_offset, &Calls::hresult});
                } else if (field.owner == exception && name == "_message") {
                    events.push_back({method.id, site.il_offset, &Calls::message});
                } else if (field.owner == argument && name == "_paramName") {
                    events.push_back({method.id, site.il_offset, &Calls::parameter});
                }
            }
        }
    }

    static void observe(void* context, U32 id, U32, U32 il_offset) noexcept {
        auto& self = *static_cast<Calls*>(context);
        for (const auto& event : self.events) {
            if (id == event.method && il_offset == event.il_offset) {
                ++(self.*event.counter);
            }
        }
    }
};

void run_driver(const types::BindingScope& scope) {
    types::InstantiationTable instances(scope);
    types::LayoutTable layouts(instances);
    vm::ManagedHeap managed(instances, layouts);
    runtime::ManagedServices services{instances, layouts, managed, true};
    vm::StaticState statics;
    struct Case {
        const char* name;
        std::int32_t arg, expected;
        unsigned core_ctors, user_ctors, parameters = 0;
    };
    constexpr Case cases[] = {
        {"Shared", 0, 1, 0, 0},
        {"ThrowMessage", -9, -2146233088, 3, 0},
        {"ThrowMessage", 17, 17, 0, 0},
        {"ThrowCustom", 27, 127, 3, 1},
        {"ThrowCustom", -4, 96, 3, 1},
        {"ThrowRange", 1, -2146233086, 6, 0, 1},
        {"ThrowNull", 2, -2147467261, 6, 0, 1},
        {"ThrowOverflow", 3, -2146233066, 6, 0},
        {"ThrowInvalid", 4, -2146233079, 5, 0},
        {"EmptyMatch", 0, 1, 0, 0},
    };
    for (const auto& c : cases) {
        const auto token = scope.image(0).resolve_i32("Nova.Tests.LiteralCases", c.name, "i32(i32)");
        const auto plan = prepare::plan_managed(instances, instances.entry({0, token}));
        const auto program = runtime::compile_calls(plan, statics);
        runtime::CallStatus status;
        Calls trace(instances, plan);
        interp::Execution execution{10000};
        execution.user = &trace;
        execution.method_trace = Calls::observe;
        const auto value = runtime::invoke_calls(program, statics, &c.arg, 1, execution, {}, &status, &services);
        std::printf("%s(%d)=%d core=%u user=%u HResult=%u ParamName=%u handlers=%llu\n", c.name, c.arg, value,
                    trace.core_constructors, trace.user_constructors, trace.hresult, trace.parameter,
                    static_cast<unsigned long long>(status.handlers));
        const unsigned handled = c.core_ctors ? 1 : 0;
        check(value == c.expected && !status.faulted && status.handlers == handled, "Driver result");
        check(trace.core_constructors == c.core_ctors && trace.message == handled && trace.code == handled &&
              trace.hresult == (handled ? c.core_ctors - 2 : 0) && trace.parameter == c.parameters &&
              trace.user_constructors == c.user_ctors, "Constructor chain incomplete");
        check(status.stress_collections != 0, "Expected stress collection");
    }
}

// Independently inspect actual CoreLib call edges. This is a dependency
// check, never an implementation of the helper or evidence of its execution.
void inspect_throw_paths(const types::BindingScope& scope) {
    using il::Code;
    using types::MethodId;
    types::InstantiationTable instances(scope);
    const auto core = *scope.core_library();
    const auto& image = scope.image(core);
    const auto entry = [&](const char* name) {
        return instances.entry({0, scope.image(0).resolve_i32("Nova.Tests.LiteralCases", name, "i32(i32)")});
    };
    const auto instruction = [&](MethodId caller, U32 offset, Code opcode) {
        const auto def = instances.method(caller).definition;
        const auto& source = scope.image(def.image);
        for (const auto& ins : il::decode(source.body(def.token).il)) {
            if (ins.il_offset == offset && ins.code == opcode) {
                return ins;
            }
        }
        throw "Unexpected framework IL";
    };
    const auto edge = [&](MethodId caller, U32 offset, const char* name, Code opcode = Code::Call) {
        const auto target = instances.bind_method(caller, instruction(caller, offset, opcode).operand);
        const auto def = instances.method(target).definition;
        check(def.image == core && image.method(def.token).name == name, "Wrong closed callee");
        check(bcl::net10::classify_service(scope, def) == bcl::net10::Service::Managed,
              "Ordinary IL replaced by a service");
        return target;
    };
    const auto array_fill = edge(entry("FillRange"), 0x1f, "Fill");
    const auto null_helper = edge(array_fill, 4, "ThrowArgumentNullException");
    const auto arg_name = edge(null_helper, 1, "GetArgumentName");
    const auto null_ctor = edge(null_helper, 6, ".ctor", Code::Newobj);
    check(instances.method(null_ctor).owner == instances.core_type("ArgumentNullException"),
          "Wrong null exception class");
    instruction(null_helper, 11, Code::Throw);
    const auto start = edge(array_fill, 15, "ThrowStartIndexArgumentOutOfRange_ArgumentOutOfRange_IndexMustBeLessOrEqual");
    const auto count = edge(array_fill, 28, "ThrowCountArgumentOutOfRange_ArgumentOutOfRange_Count");
    const auto range = edge(start, 2, "GetArgumentOutOfRangeException");
    check(range == edge(count, 3, "GetArgumentOutOfRangeException"), "Wrong range overload");
    instruction(start, 7, Code::Throw);
    instruction(count, 8, Code::Throw);
    check(edge(range, 1, "GetArgumentName") == arg_name, "Argument lookup mismatch");
    const auto resources = edge(range, 7, "GetResourceString");
    const auto range_ctor = edge(range, 12, ".ctor", Code::Newobj);
    check(instances.method(range_ctor).owner == instances.core_type("ArgumentOutOfRangeException"),
          "Wrong range exception class");
    const auto names = instruction(arg_name, 1, Code::Switch);
    const auto keys = instruction(resources, 1, Code::Switch);
    check(names.targets.size() == 97 && keys.targets.size() == 80, "Unexpected switch shape");
    for (const auto offset : names.targets) {
        metadata::string_literal(image, instruction(arg_name, offset, Code::Ldstr).operand);
    }
    const auto getter = edge(resources, keys.targets.at(4), "get_ArgumentOutOfRange_Count");
    const auto resource = edge(getter, 5, "GetResourceString");
    const auto use_keys = edge(resource, 0, "UsingResourceKeys");
    const auto manager = edge(resource, 12, "InternalGetResourceString");
    const auto field = instances.bind_field(use_keys, instruction(use_keys, 0, Code::Ldsfld).operand);
    const auto initializer = instances.initializer(instances.field(field).owner);
    const auto switch_reader = edge(initializer, 10, "GetUsingResourceKeysSwitchValue");
    edge(switch_reader, 7, "TryGetSwitch");
    edge(manager, 0x121, "get_ResourceManager");
    edge(manager, 0x128, "GetString", Code::Callvirt);
    std::printf("Static dependencies: %zu argument labels and %zu resource labels, SR initialization and lookup\n",
                names.targets.size(), keys.targets.size());

    for (const char* name : {"ResourceFallback", "FillRange"}) {
        try {
            (void)prepare::plan_managed(instances, entry(name));
        } catch (const Failure& failure) {
            std::printf("%s preparation: %s, code %d, image %u token %08x IL %08x\n", name,
                        failure.reason, static_cast<int>(failure.code), failure.image_index,
                        failure.token, failure.il_offset);
            check(failure.code == Error::Unsupported && failure.image_index == core && failure.token,
                  "Expected a located unsupported framework path");
            if ((failure.token >> 24) == 6) {
                const auto method = image.method(failure.token);
                std::printf("Method: %.*s\n", static_cast<int>(method.name.size()), method.name.data());
            } else if ((failure.token >> 24) == 4) {
                const auto& tables = image.tables();
                U32 owner = 0x02000001;
                while ((owner & 0xffffff) < tables.rows(2) &&
                       tables.column(owner + 1, 4) <= (failure.token & 0xffffff)) {
                    ++owner;
                }
                const auto type = tables.string(tables.column(owner, 1));
                const auto field_name = tables.string(tables.column(failure.token, 1));
                std::printf("Field: %.*s.%.*s\n", static_cast<int>(type.size()), type.data(),
                            static_cast<int>(field_name.size()), field_name.data());
            }
            continue;
        }
        throw "Resource-dependent path admitted without execution coverage";
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::fputs("literal_pool_test LiteralCases.dll LiteralMirror.dll System.Private.CoreLib.dll System.Runtime.dll\n", stderr);
        return 2;
    }
    try {
        const CliImage source(view(read(argv[1])));
        const CliImage mirror(view(read(argv[2])));
        const loader::FrameworkInput core(view(read(argv[3])), "win-x64", loader::FrameworkRole::CoreLib);
        const loader::FrameworkInput facade(view(read(argv[4])), "win-x64", loader::FrameworkRole::Runtime);
        const types::BindingScope scope({&source, &mirror, &core.image(), &facade.image()}, {&core, &facade});
        malformed(source, literal(source, "Shared"), core, facade);
        run(scope);
        inspect_throw_paths(scope);
        run_driver(scope);
    } catch (const Failure& failure) {
        std::fprintf(stderr, "%s token=%08x offset=%u\n", failure.reason, failure.token, failure.file_offset);
        return 1;
    } catch (const char* reason) {
        std::fprintf(stderr, "%s\n", reason);
        return 1;
    }
    std::puts("R5 #US validation, UTF16, interning, exact roots and recovery OK");
    return 0;
}
