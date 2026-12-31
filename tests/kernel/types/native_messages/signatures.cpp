#include "reference_slot.h"
#include "bcl/net10/service_catalog.h"
#include "il/decode.h"
#include "loader/framework_input.h"
#include "types/assignability.h"
#include "types/layout_table.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr;
using namespace novaclr::types;
using il::Code;

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct File {
    std::vector<std::uint8_t> data;
    explicit File(const char* path) {
        std::ifstream in(path,std::ios::binary);
        check(static_cast<bool>(in),path);
        data.assign(std::istreambuf_iterator<char>{in},{});
    }
    Bytes bytes() const { return {data.data(),static_cast<std::uint32_t>(data.size())}; }
};

void hex(Bytes value) {
    for (std::uint32_t i = 0; i < value.size; ++i) std::printf("%02x",value.data[i]);
}

// Shape evidence only. No call, field access, pointer conversion or resource
// permission follows from a declaration match, even on a trusted input.
bool slot_shape(const std::vector<il::Decoded>& body, TypeId output,
                const std::vector<TypeId>& locals, TypeId input,
                TypeId byref, TypeId wrapper, TypeId nothing,
                const MethodInstance& ctor, const MethodInstance& consumer) {
    constexpr Code sequence[] = {Code::Ldnull,Code::Stloc,Code::Ldarg,Code::Ldloca,
                                 Code::Newobj,Code::Call,Code::Ldloc,Code::Ret};
    if (body.size() != std::size(sequence)) return false;
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body[i].code != sequence[i] || !body[i].prefixes.empty()) return false;
    }
    const auto index = body[1].operand;
    return locals.size() == 1 && index < locals.size() && locals[index] == output &&
           body[2].operand == 0 && body[3].operand == index && body[6].operand == index &&
           ctor.owner == wrapper && ctor.result == nothing && ctor.parameters == std::vector<TypeId>{byref} &&
           (ctor.flags & 0x1810) == 0x1800 && consumer.result == nothing &&
           (consumer.flags & 0x2010) == 0x2010 &&
           consumer.parameters == std::vector<TypeId>{input,wrapper};
}

void inspect(const BindingScope& scope) {
    const auto core = *scope.core_library();
    const auto& image = scope.image(core);
    const auto& rows = image.tables();
    InstantiationTable table(scope);
    LayoutTable layouts(table);
    const auto owner = table.core_type("Exception");
    const auto type = table.type(owner).definition;
    const auto output = table.primitive(0x0e);
    const auto nothing = table.primitive(1);
    const auto byref = table.byref(output);
    MethodId wrapper = 0;
    for (std::uint32_t i = 1; i <= rows.rows(6); ++i) {
        const auto m = image.method(0x06000000 | i);
        if (m.owner == type.token && m.name == "GetMessageFromNativeResources" && m.parameter_count == 1) {
            check(!wrapper,"ambiguous declaration");
            wrapper = table.declared_method(owner,m.token);
        }
    }
    check(wrapper != 0,"missing wrapper");
    const auto& method = table.method(wrapper);
    const auto data = image.body(method.definition.token);
    const auto code = il::decode(data.il);
    const auto locals = table.locals(wrapper);
    check(!data.has_eh && !data.init_locals && code.size() == 8 && method.result == output &&
          method.parameters.size() == 1 && (method.flags & 0x10), "wrapper changed");
    const auto kind = method.parameters.front();
    const auto nested = table.type(kind).definition;
    check(nested.image == core && scope.enclosing(nested) == type.token &&
          rows.string(rows.column(nested.token,1)) == "ExceptionMessageKind" &&
          table.base_type(kind) == table.core_type("Enum") && layouts.integer_element(kind) == 8 &&
          kind != table.primitive(8), "lost enum identity");
    const auto producer = table.bind_method(wrapper,code[4].operand);
    const auto consumer = table.bind_method(wrapper,code[5].operand);
    const auto& ctor = table.method(producer);
    const auto& call = table.method(consumer);
    const auto slot = inspect_reference_slot(table,wrapper,producer,consumer);
    check(slot && slot->result == output && slot->borrow == byref &&
          !inspect_reference_slot(table,wrapper,consumer,producer) &&
          !inspect_reference_slot(table,wrapper,producer,wrapper), "wrong slot roles");
    const auto handle = slot->carrier;
    const auto def = table.type(handle).definition;
    check(def == scope.find_type(core,"System.Runtime.CompilerServices","StringHandleOnStack") &&
          is_byref_like(table,handle) && call.owner == owner, "wrong carrier");
    const auto matches = [&](const auto& decoded, TypeId result, TypeId param, TypeId address) {
        return slot_shape(decoded,result,locals,param,address,handle,nothing,ctor,call);
    };
    check(matches(code,output,kind,byref),"invalid output slot");
    auto changed = code;
    changed[3].operand = 1;
    check(!matches(changed,output,kind,byref) && !matches(code,table.primitive(0x1c),kind,byref) &&
          !matches(code,output,table.primitive(8),byref) && !matches(code,output,kind,table.byref(table.primitive(0x1c))),
          "lost local or declaration identity");
    changed = code;
    changed.insert(changed.begin()+5,changed[4]);
    check(!matches(changed,output,kind,byref),"ambiguous consumer");
    const auto fields = table.instance_fields(handle);
    check(fields.size() == 1 && fields.front() == slot->pointer_field, "carrier fields");
    const auto pointer = table.field(fields.front()).value;
    check(table.type(pointer).element == 0x0f && table.type(pointer).arguments == std::vector<TypeId>{nothing} &&
          pointer != table.primitive(0x18) && pointer != byref,"raw pointer was normalized");
    const auto ctor_code = il::decode(image.body(ctor.definition.token).il);
    check(ctor_code.size() == 5 && ctor_code[0].code == Code::Ldarg && !ctor_code[0].operand &&
          ctor_code[1].code == Code::Ldarg && ctor_code[1].operand == 1 &&
          ctor_code[2].code == Code::Call && ctor_code[3].code == Code::Stfld &&
          table.bind_field(producer,ctor_code[3].operand) == fields.front() &&
          ctor_code[4].code == Code::Ret, "address escape in carrier constructor");
    const auto& conversion = table.method(table.bind_method(producer,ctor_code[2].operand));
    check(conversion.arguments == std::vector<TypeId>{output} &&
          conversion.parameters == std::vector<TypeId>{byref} && conversion.result == pointer &&
          table.type(conversion.owner).definition == scope.find_type(core,"System.Runtime.CompilerServices","Unsafe") &&
          image.method(conversion.definition.token).name == "AsPointer","wrong closed pointer conversion");
    const auto target = image.method(call.definition.token);
    check(!target.rva && target.impl_flags == 0x80 && target.name == "GetMessageFromNativeResources",
          "wrong native member");
    unsigned found = 0;
    for (std::uint32_t i = 1; i <= rows.rows(28); ++i) {
        const auto key = 0x1c000000 | i;
        if (rows.column(key,1) != ((call.definition.token & 0xffffff) << 1 | 1u)) continue;
        const auto module = 0x1a000000 | rows.column(key,3);
        check(rows.column(key,0) == 0x101 && rows.string(rows.column(module,0)) == "QCall" &&
              rows.string(rows.column(key,2)) == "ExceptionNative_GetMessageFromNativeResources","wrong native map");
        ++found;
    }
    check(found == 1,"ambiguous native map");
    for (const auto id : {wrapper,producer,consumer}) {
        const auto& m = table.method(id);
        std::printf("method=%08x signature=",m.definition.token);
        hex(image.method(m.definition.token).signature);
        std::puts("");
    }
    std::printf("local=%08x signature=",data.local_signature);
    hex(rows.blob(rows.column(data.local_signature,0)));
    std::printf(" newobj=%u call=%u\n",code[4].il_offset,code[5].il_offset);
    bool denied = false;
    try {
        (void)layouts.stack(handle);
    } catch (const Failure& error) {
        if (error.code != Error::Unsupported) throw;
        denied = true;
        std::printf("general layout denied: %s\n",error.reason);
    }
    check(denied,"a private raw carrier acquired general storage");
    denied = false;
    try {
        (void)bcl::net10::classify_service(scope,call.definition);
    } catch (const Failure& error) {
        if (error.code != Error::Unsupported) throw;
        denied = true;
        std::printf("unscoped QCall denied: %s\n",error.reason);
    }
    check(denied,"unscoped native grant");
}
}  // namespace

int main(int argc,char** argv) {
    try {
        check(argc == 2,"expected a CoreLib input");
        const loader::FrameworkInput core(File(argv[1]).bytes(),"win-x64");
        const BindingScope scope({&core.image()},{&core});
        inspect(scope);
        return 0;
    } catch (const Failure& failure) {
        std::fprintf(stderr,"%s %08x\n",failure.reason,failure.token);
    } catch (const std::exception& error) {
        std::fprintf(stderr,"%s\n",error.what());
    }
    return 1;
}
