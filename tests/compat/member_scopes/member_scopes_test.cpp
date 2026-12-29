#include "metadata/assembly_refs.h"
#include "vm/loading/load_context.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace novaclr::vm::loading;
namespace metadata = novaclr::metadata;
using Bytes = std::vector<uint8_t>;

Bytes read_dll(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path);
    }
    return {std::istreambuf_iterator<char>(file), {}};
}

template<class Range>
std::string hex(const Range& bytes) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (uint8_t value : bytes) {
        result += digits[value >> 4];
        result += digits[value & 15];
    }
    return result;
}

uint32_t reference(const metadata::Tables& tables, std::string_view name) {
    for (uint32_t row = 1; row <= tables.count(35); ++row) {
        if (tables.string(tables.get(35, row, 6)) == name) {
            return row;
        }
    }
    throw std::runtime_error("fixture assembly reference missing");
}

std::string declaration(const MethodLocation& result) {
    std::ostringstream line;
    line << hex(result.type.mvid) << ' ' << (0x02000000u | result.type.type_rid)
         << ' ' << result.token << ' ' << result.flags << ' ' << result.impl_flags
         << ' ' << hex(result.signature);
    return line.str();
}

std::string describe(const LoadContext& context, const AssemblyHandle& caller, uint32_t token) {
    try {
        return declaration(context.describe_member(caller, token));
    } catch (const metadata::ParseError& error) {
        if (error.status != 4) {
            throw;
        }
        return "missing";
    }
}

void reject_handle(const LoadContext& context, const AssemblyHandle& caller, uint32_t token) {
    try {
        context.describe_member(caller, token);
    } catch (const metadata::ParseError& error) {
        if (error.status == 2) {
            return;
        }
        throw;
    }
    throw std::runtime_error("accepted a foreign or stale source handle");
}

// A later resolver can retire an earlier grant before the visitor commits.
// Use the compiled AssemblyRef order so a compiler change cannot skip that window.
void check_pending_shares() {
    const auto data = read_dll("Data.dll");
    const auto provider = read_dll("Provider.dll");
    const auto consumer = read_dll("Consumer.dll");
    const metadata::PeView source(consumer);
    const metadata::Tables tables(source);
    const auto runtime = metadata::read_assembly_ref(source, tables, reference(tables, "System.Runtime"));
    const auto data_rid = reference(tables, "Data");
    const auto provider_rid = reference(tables, "Provider");
    const bool data_first = data_rid < provider_rid;
    const auto first = data_first ? data_rid : provider_rid;
    const auto second = data_first ? provider_rid : data_rid;
    const auto first_offset = tables.offset(35, first, 6);
    const auto load_grant = [&](LoadContext& owner, uint32_t rid) {
        if (rid == data_rid) return owner.load({data}, {runtime});
        return owner.load({provider, data}, {runtime});
    };
    enum class Change { Supply, AnotherOwner, Reload, Destroy };
    for (const auto change : {Change::Supply, Change::AnotherOwner, Change::Reload, Change::Destroy}) {
        auto origin = std::make_unique<LoadContext>();
        auto grant = load_grant(*origin, first);
        LoadContext other;
        const auto independent = load_grant(other, second);
        int requests = 0;
        int unloads = 0;
        LoadEvents events;
        events.unloading.emplace_back([&] { ++unloads; });
        events.resolving.emplace_back([&](const ResolutionRequest& request) -> Resolution {
            ++requests;
            if (request.reference_rid == first) return {ResolutionDecision::Share, {}, grant};
            if (request.reference_rid != second) throw std::runtime_error("unexpected dependency");
            if (requests == 2) {
                if (change == Change::Destroy) {
                    origin.reset();
                } else if (origin->unload() != 0) {
                    throw std::runtime_error("cannot retire first grant");
                } else if (change == Change::Reload) {
                    grant = load_grant(*origin, first);
                }
                if (change == Change::Supply) {
                    return {ResolutionDecision::Supply, data_first ? provider : data};
                }
            }
            return {ResolutionDecision::Share, {}, independent};
        });
        LoadContext visitor(std::move(events));
        try {
            visitor.load({consumer}, {runtime});
            throw std::runtime_error("published a grant retired by a later resolver");
        } catch (const metadata::ParseError& error) {
            if (error.status != 2 || error.offset != first_offset) throw;
        }
        if (requests != 2 || visitor.unload() != 0 || unloads != 0) {
            throw std::runtime_error("retired grant left a published generation");
        }
        if (!origin) origin = std::make_unique<LoadContext>();
        if (change != Change::Reload) grant = load_grant(*origin, first);
        const auto caller = visitor.load({consumer}, {runtime});
        const auto first_module = visitor.dependency(caller, first);
        const auto second_module = visitor.dependency(caller, second);
        const auto first_name = data_first ? "Sample.Family+Tag" : "Sample.Bridge";
        const auto second_name = data_first ? "Sample.Bridge" : "Sample.Family+Tag";
        const auto a = visitor.resolve(first_module, first_name);
        const auto b = visitor.resolve(second_module, second_name);
        if (requests != 4 || !visitor.same_type(a, *origin, origin->resolve(grant, first_name)) ||
            !visitor.same_type(b, other, other.resolve(independent, second_name))) {
            throw std::runtime_error("retry did not bind both live grants");
        }
        if (origin->unload() != 0 || other.unload() != 0 ||
            !visitor.same_type(a, visitor, visitor.resolve(first_module, first_name)) ||
            !visitor.same_type(b, visitor, visitor.resolve(second_module, second_name)) ||
            visitor.unload() != 0 || unloads != 1) {
            throw std::runtime_error("published grants did not survive provider unload");
        }
    }
}

std::string probe(const LoadContext& context, const AssemblyHandle& caller,
                  const metadata::Image& image, bool shared) {
    std::ostringstream rows;
    const metadata::ByteReader reader(image.bytes);
    for (const auto& method : image.methods) {
        if (method.type != "Sample.Calls") {
            continue;
        }
        const auto end = method.il_offset + method.il_size;
        if ((method.il_size != 6 && method.il_size != 7) ||
            (method.il_size == 7 && reader.read8(method.il_offset) != 0x02) ||
            reader.read8(end - 6) != 0x28 || reader.read8(end - 1) != 0x2a) {
            throw std::runtime_error("expected a single direct call");
        }
        const uint32_t token = reader.read32(end - 5);
        rows << (shared ? "shared " : "split ") << token << ' ' << describe(context, caller, token) << '\n';
    }
    return rows.str();
}

void check(bool shared) {
    const auto data = read_dll("Data.dll");
    const auto provider = read_dll("Provider.dll");
    const auto consumer = read_dll("Consumer.dll");
    const metadata::PeView source(consumer);
    const metadata::Tables tables(source);
    const auto data_rid = reference(tables, "Data");
    const auto data_ref = metadata::read_assembly_ref(source, tables, data_rid);
    const auto provider_rid = reference(tables, "Provider");
    const auto provider_ref = metadata::read_assembly_ref(source, tables, provider_rid);
    const auto runtime_ref = metadata::read_assembly_ref(source, tables, reference(tables, "System.Runtime"));

    LoadContext origin;
    const auto bridge = origin.load({provider, data}, {runtime_ref});
    const metadata::PeView target(provider);
    const auto provider_data_rid = reference(metadata::Tables(target), "Data");
    const auto owner_data = origin.dependency(bridge, provider_data_rid);
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest& request) -> Resolution {
        if (request.assembly == provider_ref) {
            return {ResolutionDecision::Share, {}, bridge};
        }
        if (shared && request.assembly == data_ref) {
            return {ResolutionDecision::Share, {}, owner_data};
        }
        return {};
    });
    LoadContext visitor(events);
    std::vector<Bytes> images{consumer};
    if (!shared) {
        images.push_back(data);
    }
    const auto caller = visitor.load(images, {runtime_ref});
    const auto borrowed = visitor.dependency(caller, provider_rid);
    const auto retained = visitor.resolve(borrowed, "Sample.Bridge");
    const auto data_tag = visitor.resolve(visitor.dependency(borrowed, provider_data_rid), "Sample.Family+Tag");
    const auto local = visitor.resolve(visitor.dependency(caller, data_rid), "Sample.Family+Tag");
    const auto other = origin.resolve(owner_data, "Sample.Family+Tag");
    if (visitor.same_type(local, origin, other) != shared ||
        visitor.same_type(local, visitor, data_tag) != shared ||
        !visitor.same_type(data_tag, origin, other) ||
        visitor.describe(local).mvid != origin.describe(other).mvid ||
        !visitor.same_type(retained, origin, origin.resolve(bridge, "Sample.Bridge"))) {
        throw std::runtime_error("unexpected Data identity");
    }
    const auto image = metadata::parse_image(consumer.data(), consumer.size());
    const auto before = probe(visitor, caller, image, shared);
    const metadata::Method* scalar = nullptr;
    if (metadata::resolve_method(image, "Sample.Calls", "Read", "i32(i32)", scalar) != 0 || !scalar) {
        throw std::runtime_error("missing scalar control");
    }
    const auto token = metadata::ByteReader(image.bytes).read32(scalar->il_offset + scalar->il_size - 5);
    const auto copy = visitor.describe_member(caller, token);
    const auto snapshot = declaration(copy);
    const auto bridge_location = visitor.describe(retained);
    reject_handle(visitor, bridge, token);
    if (origin.unload() != 0 || probe(visitor, caller, image, shared) != before) {
        throw std::runtime_error("shared signature changed after unloading provider");
    }
    // A new load of identical bytes cannot retarget the already published
    // closure, even when both Data edges had originally been shared.
    const auto replacement = origin.load({provider, data}, {runtime_ref});
    const auto bridge_again = origin.resolve(replacement, "Sample.Bridge");
    const auto data_again = origin.resolve(origin.dependency(replacement, provider_data_rid), "Sample.Family+Tag");
    reject_handle(origin, bridge, token);
    if (origin.describe(bridge_again).mvid != bridge_location.mvid ||
        visitor.same_type(retained, origin, bridge_again) || visitor.same_type(data_tag, origin, data_again) ||
        visitor.same_type(local, visitor, data_tag) != shared || probe(visitor, caller, image, shared) != before) {
        throw std::runtime_error("provider reload changed a retained definition");
    }
    if (origin.unload() != 0 || visitor.unload() != 0) {
        throw std::runtime_error("unexpected unload failure");
    }
    reject_handle(visitor, caller, token);
    if (declaration(copy) != snapshot || copy.type.assembly != bridge_location.assembly ||
        copy.type.mvid != bridge_location.mvid || copy.type.type_rid != bridge_location.type_rid) {
        throw std::runtime_error("member description did not retain its own data");
    }
    std::cout << before;
}

}  // namespace

int main() {
    try {
        check_pending_shares();
        std::cout << "PASS pending grants: supply, independent owner, reload, destruction, retry and retention\n";
        check(false);
        check(true);
        return 0;
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << error.reason << " status " << error.status << " offset " << error.offset << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}
