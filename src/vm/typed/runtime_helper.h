#ifndef NOVACLR_VM_TYPED_RUNTIME_HELPER_H
#define NOVACLR_VM_TYPED_RUNTIME_HELPER_H

#include <cstdint>
#include <map>
#include <vector>

namespace novaclr::metadata { struct MethodSpec; struct TypeNode; }

namespace novaclr::vm::typed {

struct BindingRequest;
struct Call;
struct Module;
class Storage;
class StringPool;

// Image-owned, non-reusable virtual ranges. No returned value aliases native
// storage. A Marshal operation must resolve the entire access in this image.
class TypeMemory {
public:
    uint64_t allocate(Storage& storage, uint32_t owner, int32_t size);
    static bool handles(uint32_t id);
    uint64_t invoke(Storage& storage, StringPool& strings, const Call& call, uint64_t first, uint64_t second);
    uint64_t access(uint64_t address, int32_t offset, uint32_t width, bool write, uint64_t data);
    template<class Transfer>
    void copy(uint64_t address, uint32_t count, Transfer transfer) {
        auto* data = range(address, 0, count);
        for (uint32_t i = 0; i < count; ++i) transfer(i, data[i]);
    }
private:
    enum class Family { Type, Global, Task, BStr };
    enum class Codec { Unicode, Utf8, Ansi };
    uint64_t reserve(Storage& storage, Family family, uint32_t owner, uint32_t size);
    uint64_t resize(Storage& storage, Family family, uint64_t address, uint64_t size);
    void release(Family family, uint64_t address, bool clear);
    uint64_t encode(Storage& storage, StringPool& strings, Family family, Codec codec, uint32_t text);
    uint32_t decode(StringPool& strings, Codec codec, uint64_t address, bool counted, int32_t length, bool bstr);
    uint8_t* range(uint64_t address, int32_t offset, uint32_t width);
    struct Block {
        Family family;
        uint32_t owner;
        std::vector<uint8_t> bytes;
    };
    std::map<uint64_t, Block> blocks_;
    struct ErrorSlots {
        uint32_t platform = 0;
        uint32_t pinvoke = 0;
    };
    std::map<uint64_t, ErrorSlots> errors_;
};

enum class RuntimeHelperOp : uint32_t {
    Hash = 1, Equals, ObjectValue, SubArray, HasReferences, NoReferences,
    DynamicSupported, DynamicCompiled, FeatureSupported, StringOffset,
    EnsureStack, TryEnsureStack, LegacyNoOp, PrepareDelegate, InitializeArray,
    UninitializedObject, SizeOf, TypeHandle, RunClassConstructor,
    MarshalSize1, MarshalSize2, MarshalSize4, MarshalSize8, HardwareUnavailable, VectorElementSupported,
    BoxBytes, AllocateArray, GuaranteedCleanup,
    TypeModule, ModuleHandle, MethodHandle, RunModuleConstructor, PrepareMethod,
    AllocateTypeMemory, ReadByte, ReadInt16, ReadInt32, ReadInt64, ReadIntPtr,
    WriteByte, WriteInt16, WriteInt32, WriteInt64, WriteIntPtr,
    CopyToArray, CopyFromArray, ReadStructure, WriteStructure,
    NumericsAccelerated, VectorCountBase = 0x100
};

bool bind_runtime_helper(const BindingRequest& request, Call& result);
// Resolve an already closed argument against the same GC layout as the
// public RuntimeHelpers intrinsic. False means the type is unsupported.
bool query_reference_layout(const Module& module, const metadata::TypeNode& type, bool& has_references);
bool bind_reference_query(const Module& module, const metadata::MethodSpec& spec, Call& result);

}  // namespace novaclr::vm::typed

#endif
