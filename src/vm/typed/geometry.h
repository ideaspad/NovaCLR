#ifndef NOVACLR_VM_TYPED_GEOMETRY_H
#define NOVACLR_VM_TYPED_GEOMETRY_H

#include "vm/typed/bind_extension.h"
#include "vm/typed/numbers.h"

#include <array>
#include <vector>

namespace novaclr::vm::typed {

struct GeometryError { const char* type; };
Type geometry_type(const Module& module, uint32_t row);
bool bind_geometry(const BindingRequest& request, Call& call);
bool bind_constrained_geometry(const Module& module, uint32_t token, uint32_t constraint, Call& result);
bool bind_geometry_field(const Module& module, uint32_t token, Call& call);
bool geometry_ctor(const Call& call);
bool geometry_readonly(const Call& call);

// Snapshot each write so copies continue to refer to their original components.
class StringPool;
class Storage;
class Geometry {
public:
    using Components = std::array<uint32_t, 4>;
    uint32_t box(Storage& storage, uint32_t token, uint32_t id) const;
    uint64_t unbox(const Storage& storage, uint32_t ref);
    Number invoke(const Call& call, uint32_t& receiver, Number* args, StringPool& strings);
    Number field(const Call& call, uint32_t& receiver, const Number* write);
    Number invoke_box(uint64_t box, bool hash, StringPool& strings) const;
    bool equal_boxes(uint64_t left, uint64_t right) const;
private:
    friend class GeometryBridge;
    friend class SingleBuffer;
    friend class LinkedVectorIO;
    std::vector<Components> values_{{}};
};

}  // namespace novaclr::vm::typed
#endif
