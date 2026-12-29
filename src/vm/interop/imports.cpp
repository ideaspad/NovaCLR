#include "vm/interop/imports.h"

#include "metadata/image.h"
#include "metadata/tables.h"

#include <algorithm>

namespace novaclr::vm::interop {
namespace {

using metadata::Tables;
constexpr uint32_t method_def = 0x06000000;
constexpr uint32_t pinvoke_impl = 0x2000;

// A recycled OS thread ID must not inherit an old thread's permit table.
const std::shared_ptr<const int>& owner() {
    thread_local const auto identity = std::make_shared<const int>(0);
    return identity;
}

bool identifier(std::string_view text) {
    return !text.empty() && text.front() != '.' &&
           std::all_of(text.begin(), text.end(), [](char c) {
               return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
           });
}

bool scalar(const std::vector<uint8_t>& blob) {
    // DEFAULT, compressed parameter count (0..2), I4 return, then I4 arguments.
    return blob.size() >= 3 && blob[0] == 0 && blob[1] <= 2 &&
           blob.size() == 3u + blob[1] &&
           std::all_of(blob.begin() + 2, blob.end(), [](uint8_t b) { return b == 8; });
}

bool library_import(const Tables& tables, uint32_t ctor) {
    if ((ctor & 7) != 3 || tables.string(tables.get(10, ctor >> 3, 1)) != ".ctor") {
        return false;
    }
    const auto parent = tables.get(10, ctor >> 3, 0);
    return (parent & 7) == 1 &&
           tables.string(tables.get(1, parent >> 3, 1)) == "LibraryImportAttribute" &&
           tables.string(tables.get(1, parent >> 3, 2)) == "System.Runtime.InteropServices";
}

void unsupported(Declaration& d, size_t offset, const char* reason) {
    if (!d.unsupported) {
        d.unsupported_offset = offset;
        d.unsupported = reason;
    }
}

void read_maps(const metadata::PeView& image, const Tables& tables,
               std::map<uint32_t, Declaration>& declarations) {
    if (tables.count(28) > 4096) {
        throw Error{7, 0, tables.count_offset(28), {}, "too many imports"};
    }
    for (uint32_t row = 1; row <= tables.count(28); ++row) {
        const uint32_t forwarded = tables.get(28, row, 1);
        const auto source = tables.offset(28, row, 1);
        if (!(forwarded & 1)) {
            throw Error{5, 0, source, {}, "field import"};
        }
        const uint32_t rid = forwarded >> 1;
        const auto token = method_def | rid;
        const auto flags = tables.get(6, rid, 2);
        if (!(flags & pinvoke_impl) || declarations.count(token)) {
            throw Error{3, token, source, {}, "unexpected or duplicate ImplMap"};
        }
        const auto name = tables.string(tables.get(6, rid, 3));
        const auto module = tables.string(tables.get(26, tables.get(28, row, 3), 0));
        const auto entry = tables.string(tables.get(28, row, 2));
        const auto blob = tables.blob(tables.get(6, rid, 4));
        const auto start = tables.offset(28, row, 0);
        if (name.size() > 256 || module.size() > 256 || entry.size() > 256 || blob.size > 128) {
            throw Error{7, token, start, {}, "import declaration limit"};
        }
        const auto bytes = image.bytes().data() + blob.offset;
        Declaration d{token, std::string(name), std::string(module), std::string(entry),
                      static_cast<uint16_t>(tables.get(28, row, 0)), {bytes, bytes + blob.size}, start};
        if (!identifier(module) || !identifier(entry)) {
            unsupported(d, tables.offset(28, row, !identifier(module) ? 3 : 2), "invalid import name");
        }
        if (d.flags != 0x0101 && d.flags != 0x0201) {
            unsupported(d, start, "requires ExactSpelling and platform or cdecl");
        }
        // Only visibility, HideBySig, Static and PinvokeImpl are meaningful here.
        if (!(flags & 0x10) || (flags & ~0x2097u) || tables.get(6, rid, 0) ||
            tables.get(6, rid, 1) != 0x80) {
            unsupported(d, tables.offset(6, rid, 0), "requires static extern PreserveSig");
        }
        if (!scalar(d.signature)) {
            unsupported(d, blob.offset, "requires signed i32 signature");
        }
        declarations.emplace(token, std::move(d));
    }
}

void check_metadata(const Tables& tables, std::map<uint32_t, Declaration>& declarations) {
    // Parameter attributes and method-level calling convention overrides are
    // not reflected in the ImplMap flags. Accept plain parameter rows only.
    std::map<uint32_t, Declaration*> parameters;
    for (uint32_t rid = 1; rid <= tables.count(6); ++rid) {
        if (!(tables.get(6, rid, 2) & pinvoke_impl)) {
            continue;
        }
        const auto token = method_def | rid;
        const auto it = declarations.find(token);
        if (it == declarations.end()) {
            throw Error{3, token, tables.offset(6, rid, 2), {}, "missing ImplMap"};
        }
        auto& d = it->second;
        const auto first = tables.get(6, rid, 5);
        const auto end = rid == tables.count(6) ? tables.count(8) + 1 : tables.get(6, rid + 1, 5);
        if (end < first || !first || end > tables.count(8) + 1) {
            throw Error{3, token, tables.offset(6, rid, 5), {}, "invalid ParamList"};
        }
        if (end - first > 3 || tables.count(7)) {
            unsupported(d, tables.offset(6, rid, 5), "unsupported parameter list");
            continue;
        }
        for (uint32_t p = first; p < end; ++p) {
            parameters.emplace(p, &d);
            if (tables.get(8, p, 0)) {
                unsupported(d, tables.offset(8, p, 0), "parameter flags");
            }
        }
    }
    for (uint32_t i = 1; i <= tables.count(13); ++i) {
        const auto parent = tables.get(13, i, 0);
        const auto it = parameters.find(parent >> 1);
        if ((parent & 1) && it != parameters.end()) {
            unsupported(*it->second, tables.offset(13, i, 0), "parameter marshalling");
        }
    }
    for (uint32_t i = 1; i <= tables.count(12); ++i) {
        const auto parent = tables.get(12, i, 0);
        if ((parent & 31) == 0) {
            const auto it = declarations.find(method_def | (parent >> 5));
            if (it != declarations.end() && !library_import(tables, tables.get(12, i, 1))) {
                unsupported(it->second, tables.offset(12, i, 1), "unsupported method attribute");
            }
        } else if ((parent & 31) == 4) {
            const auto it = parameters.find(parent >> 5);
            if (it != parameters.end()) {
                unsupported(*it->second, tables.offset(12, i, 1), "unsupported parameter attribute");
            }
        }
    }
}

}  // namespace

Imports::Imports(const metadata::PeView& image) try : owner_(owner()) {
    const Tables tables(image);
    read_maps(image, tables, declarations_);
    check_metadata(tables, declarations_);
} catch (const metadata::ParseError& e) {
    throw Error{e.status, 0, e.offset, {}, e.reason};
}

void Imports::check_owner(uint32_t method, Site site) const {
    if (owner_ != owner() || state_ == State::Calling || state_ == State::Closed) {
        throw Error{8, method, 0, site, "wrong thread, reentry or closed imports"};
    }
}

const Declaration& Imports::resolve(uint32_t method, Site site) const {
    const auto it = declarations_.find(method);
    if (it == declarations_.end()) {
        throw Error{4, method, 0, site, "no import for MethodDef"};
    }
    const auto& d = it->second;
    if (d.unsupported) {
        throw Error{5, method, d.unsupported_offset, site, d.unsupported};
    }
    return d;
}

void Imports::permit(uint32_t method, std::string_view module, std::string_view entry,
                     Convention convention, Target target) {
    check_owner(method, {});
    if (state_ != State::Configuring) {
        throw Error{8, method, 0, {}, "imports sealed"};
    }
    const auto& d = resolve(method, {});
    if (d.module != module || d.entry != entry ||
        (d.flags & 0xff00) != static_cast<uint16_t>(convention) || target.index() != d.signature[1]) {
        throw Error{4, method, d.map_offset, {}, "import permit mismatch"};
    }
    if (std::visit([](auto fn) { return fn == nullptr; }, target)) {
        throw Error{2, method, d.map_offset, {}, "null import target"};
    }
    if (!targets_.emplace(method, target).second) {
        throw Error{8, method, d.map_offset, {}, "duplicate permit"};
    }
}

void Imports::seal() {
    check_owner(0, {});
    if (state_ != State::Configuring) {
        throw Error{8, 0, 0, {}, "imports sealed"};
    }
    state_ = State::Ready;
}

void Imports::invoke(uint32_t method, const int32_t* args, uint32_t count,
                     int32_t& result, Site site) {
    check_owner(method, site);
    if (state_ != State::Ready) {
        throw Error{8, method, 0, site, "imports not sealed"};
    }
    const auto& d = resolve(method, site);
    const auto it = targets_.find(method);
    if (it == targets_.end()) {
        throw Error{4, method, d.map_offset, site, "unregistered import"};
    }
    if (count != it->second.index() || (count && !args)) {
        throw Error{2, method, d.map_offset, site, "invalid import arguments"};
    }
    state_ = State::Calling;
    try {
        switch (count) {
        case 0: result = std::get<0>(it->second)(); break;
        case 1: result = std::get<1>(it->second)(args[0]); break;
        case 2: result = std::get<2>(it->second)(args[0], args[1]); break;
        }
    } catch (...) {
        state_ = State::Ready;
        throw Error{6, method, d.map_offset, site, "import target threw"};
    }
    state_ = State::Ready;
}

void Imports::close() {
    check_owner(0, {});
    targets_.clear();
    state_ = State::Closed;
}

}  // namespace novaclr::vm::interop
