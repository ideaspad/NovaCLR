#ifndef NOVACLR_VM_TYPED_ARRAY_STATICS_H
#define NOVACLR_VM_TYPED_ARRAY_STATICS_H

#include "vm/typed/array_bind.h"
#include "vm/typed/binary.h"
#include "vm/typed/char_span.h"
#include "vm/typed/strings.h"

#include <array>

namespace novaclr::vm::typed {

// Framework definitions may be seen by several image heaps. Their immutable
// empty vectors have no outgoing references to any of those heaps. Keep the
// allocation and its identity here until the defining context is destroyed.
class ArrayStatics final {
public:
    ArrayStatics() = default;
    explicit ArrayStatics(std::shared_ptr<ArrayStatics> framework) : framework_(std::move(framework)) {}

    // Private contexts may share framework vectors, but cannot publish their
    // named static slots into the host or see a sibling's private definitions.
    ArrayStatics& framework() { return framework_ ? *framework_ : *this; }

    // Like empty vectors, immutable framework values belong to the defining
    // image in this context. Store words only, never an invocation's pool ID.
    struct WideFields {
        std::map<uint32_t, std::array<uint32_t, 4>> values;
        std::shared_ptr<const InitializationFailure> failure;
    };
    WideFields& wide_fields(const Image& image, uint32_t owner) {
        auto& types = framework().wide_fields_;
        const auto key = std::make_pair(&image, owner);
        const auto it = types.find(key);
        if (it != types.end()) return it->second;
        if (types.size() >= 65536) throw StorageError{7, "linked value static limit"};
        return types.try_emplace(key).first->second;
    }

    struct Allocation {
        Kind kind{};
        uint32_t id = 0;
        std::unique_ptr<Storage> objects;
        std::unique_ptr<StringPool> strings;
        std::unique_ptr<Bytes> bytes;
        std::unique_ptr<Chars> chars;
        std::unique_ptr<ArrayViews> wide;
        uint32_t local_id = 0;
        // The same empty array has one GC identity. Each caller sees its
        // own TypeRef (or the TypeDef in the declaring module) for GetType.
        struct Projection {
            uint32_t identity;
            std::vector<uint32_t> views;
        };
        std::map<const Image*, Projection> projections;

        void project(const Image* image, uint32_t identity, const std::vector<uint32_t>& views) {
            if (!image || !identity || !objects || kind != Kind::ObjectArray)
                throw StorageError{3, "invalid named array projection"};
            // A later registration can resolve a previously missing alias.
            // The current plan fixes the canonical token for this lifetime.
            const auto current = projections.find(image);
            if (current != projections.end() && current->second.identity == identity &&
                current->second.views == views) return;
            projections.insert_or_assign(image, Projection{identity, views});
        }
    };

    Allocation& field(const Image& owner, std::vector<uint64_t> key) {
        auto& fields = definitions_[&owner];
        const auto existing = fields.find(key);
        if (existing != fields.end()) return existing->second;
        if (size_ >= 65536) throw StorageError{7, "linked array static limit"};
        auto& field = fields.try_emplace(std::move(key)).first->second;
        ++size_;
        return field;
    }

    Allocation allocate(const Image& owner, Kind kind, int32_t length) {
        if (length != 0) throw StorageError{3, "linked array has outgoing storage"};
        Allocation value;
        value.kind = kind;
        if (kind == Kind::ObjectArray || kind == Kind::Array ||
            kind == Kind::SingleArray || kind == Kind::U32Array) {
            Plan plan;
            plan.image = &owner;
            value.objects = std::make_unique<Storage>(plan);
            // GC references come from the process-wide non-reusing sequence.
            value.id = kind == Kind::ObjectArray ? value.objects->object_array(length)
                                                 : value.objects->array(length);
        } else {
            switch (kind) {
            case Kind::StringArray:
                value.strings = std::make_unique<StringPool>();
                value.local_id = value.strings->new_array(length);
                break;
            case Kind::BooleanArray: case Kind::ByteArray: case Kind::I8Array:
                value.bytes = std::make_unique<Bytes>();
                value.local_id = value.bytes->create(length);
                break;
            case Kind::CharArray: case Kind::I16Array: case Kind::U16Array:
                value.chars = std::make_unique<Chars>();
                value.local_id = value.chars->create(length);
                break;
            case Kind::LongArray: case Kind::ULongArray: case Kind::DoubleArray:
                value.wide = std::make_unique<ArrayViews>();
                value.local_id = value.wide->create_long(length);
                break;
            default:
                throw StorageError{3, "invalid linked array element"};
            }
            // Local indices live below this range. Bit 31 still denotes a
            // string-backed character span, even in a different image heap.
            if (next_pool_ >= 0x80000000u) throw StorageError{7, "linked vector pool limit"};
            value.id = next_pool_++;
        }
        return value;
    }

    // A zero-capacity stream can expose Array.Empty<byte>() before the first
    // managed ldsfld. Reserve storage in this exact image without marking its
    // field initialized. Real linked fields always have a nonempty closed key.
    uint32_t stream_empty(const Image& owner) {
        auto& fields = definitions_[&owner];
        for (const auto& entry : fields)
            if (entry.second.kind == Kind::ByteArray && entry.second.id) return entry.second.id;
        auto& pending = field(owner, {});
        pending = allocate(owner, Kind::ByteArray, 0);
        return pending.id;
    }

    Allocation new_static(const Image& owner, Kind kind, int32_t length) {
        if (kind == Kind::ByteArray && !length) {
            auto& fields = definitions_[&owner];
            const auto found = fields.find({});
            if (found != fields.end() && found->second.id) {
                // Leave the owner intact until .cctor returns successfully.
                Allocation borrowed;
                borrowed.kind = kind;
                borrowed.id = found->second.id;
                return borrowed;
            }
        }
        return allocate(owner, kind, length);
    }

    void publish_static(const Image& owner, Allocation& target, Allocation&& value) {
        if (value.kind == Kind::ByteArray && !value.bytes) {
            auto& fields = definitions_.at(&owner);
            const auto pending = fields.find({});
            if (pending == fields.end() || !pending->second.bytes || pending->second.id != value.id)
                throw StorageError{3, "invalid empty byte storage"};
            target = std::move(pending->second);
            fields.erase(pending);
            --size_;
        } else {
            target = std::move(value);
        }
    }

    // Trace each definition's static root in its own heap. A collection in
    // a calling image must not transfer that reference to its local GC.
    void collect(int32_t generation) const {
        if (framework_) framework_->collect(generation);
        for (const auto& image : definitions_)
            for (const auto& item : image.second)
                if (item.second.objects) item.second.objects->collect({item.second.id}, generation);
    }

    const Allocation* gc_array(uint32_t id) const {
        if (!id) return nullptr;
        for (const auto& image : definitions_)
            for (const auto& item : image.second)
                if (item.second.objects && item.second.id == id) return &item.second;
        const auto* parent = framework_ ? framework_->gc_array(id) : nullptr;
        return parent && parent->projections.empty() ? parent : nullptr;
    }

    const Allocation* pool(uint32_t id) const {
        if (framework_) return framework_->pool(id);
        if (id < first_pool || id >= next_pool_) return nullptr;
        for (const auto& image : definitions_)
            for (const auto& item : image.second)
                if (!item.second.objects && item.second.id == id) return &item.second;
        return nullptr;
    }

    const Allocation* find(Kind kind, uint32_t id) const {
        const auto* value = kind == Kind::ObjectArray || kind == Kind::Array ||
            kind == Kind::SingleArray || kind == Kind::U32Array ? gc_array(id) : pool(id);
        return value && value->kind == kind ? value : nullptr;
    }

private:
    std::shared_ptr<ArrayStatics> framework_;
    static constexpr uint32_t first_pool = 0x40000000u;
    std::map<const Image*, std::map<std::vector<uint64_t>, Allocation>> definitions_;
    size_t size_ = 0;
    uint32_t next_pool_ = first_pool;
    std::map<std::pair<const Image*, uint32_t>, WideFields> wide_fields_;
};

}  // namespace novaclr::vm::typed

#endif
