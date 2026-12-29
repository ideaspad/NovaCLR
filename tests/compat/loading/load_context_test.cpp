#include "vm/loading/load_context.h"

#include "metadata/pe.h"
#include "metadata/tables.h"
#include "vm/loading/resource_reader.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <thread>
#include <utility>

namespace {

using namespace novaclr::vm::loading;
using novaclr::metadata::ParseError;
using Bytes = std::vector<uint8_t>;
using Inputs = std::vector<Bytes>;
const std::vector<std::string> platform{
    "System.Runtime, Version=10.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"
};

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); \
        return false; \
    } \
} while (0)

Bytes read_dll(const std::string& directory, const std::string& name) {
    std::ifstream stream(directory + "/" + name + ".dll", std::ios::binary);
    if (!stream) {
        throw ParseError{2, 0, "missing DLL fixture"};
    }
    return Bytes(std::istreambuf_iterator<char>{stream}, {});
}

template<class Operation>
bool rejects(int32_t code, Operation operation) {
    try {
        operation();
    } catch (const ParseError& error) {
        if (error.status != code) {
            std::fprintf(stderr, "unexpected %d: %s\n", error.status, error.reason);
        }
        return error.status == code && error.reason[0];
    }
    return false;
}

std::string hex(const Bytes& bytes) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    for (const auto byte : bytes) {
        result += digits[byte >> 4];
        result += digits[byte & 15];
    }
    return result;
}

std::string describe_resource(const std::optional<ResourceValue>& value) {
    if (!value) {
        return "none";
    }
    if (const auto* text = std::get_if<std::string>(&*value)) {
        return "s:" + hex(Bytes(text->begin(), text->end()));
    }
    if (const auto* bytes = std::get_if<Bytes>(&*value)) {
        return "b:" + hex(*bytes);
    }
    if (const auto* stream = std::get_if<ResourceStream>(&*value)) {
        return "stream:" + hex(stream->bytes);
    }
    if (const auto* amount = std::get_if<ResourceDecimal>(&*value)) {
        const auto& bits = amount->bits;
        return "decimal:" + std::to_string(bits[0]) + "," + std::to_string(bits[1]) +
               "," + std::to_string(bits[2]) + "," + std::to_string(bits[3]);
    }
    if (const auto* span = std::get_if<ResourceTimeSpan>(&*value)) {
        return "duration:" + std::to_string(span->ticks);
    }
    if (const auto* date = std::get_if<ResourceDateTime>(&*value)) {
        return "date:" + std::to_string(date->ticks) + (date->utc ? ",Utc" : ",Unspecified");
    }
    if (const auto* flag = std::get_if<bool>(&*value)) {
        return *flag ? "true" : "false";
    }
    if (const auto* number = std::get_if<int32_t>(&*value)) {
        return "Int32:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<uint32_t>(&*value)) {
        return "UInt32:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<int64_t>(&*value)) {
        return "Int64:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<uint64_t>(&*value)) {
        return "UInt64:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<char16_t>(&*value)) {
        return "Char:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<uint8_t>(&*value)) {
        return "Byte:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<int8_t>(&*value)) {
        return "SByte:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<int16_t>(&*value)) {
        return "Int16:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<uint16_t>(&*value)) {
        return "UInt16:" + std::to_string(*number);
    }
    if (const auto* number = std::get_if<float>(&*value)) {
        int32_t bits;
        std::memcpy(&bits, number, sizeof(bits));
        return "f:" + std::to_string(bits);
    }
    if (const auto* number = std::get_if<double>(&*value)) {
        int64_t bits;
        std::memcpy(&bits, number, sizeof(bits));
        return "d:" + std::to_string(bits);
    }
    return "unexpected type";
}

bool test_satellite_bindings(const std::string& directory) {
    std::ifstream oracle(directory + "/satellite-bindings.txt");
    const auto peer = read_dll(directory, "binding-peer");
    size_t rows = 0;
    for (const std::string mode : {"preload", "resolve"}) {
        const bool preloaded = mode == "preload";
        for (const std::string spelling : {"canonical", "mixed"}) {
            for (int revision : {0, 1, 2}) {
                const auto id = mode + "-" + spelling + "-" + std::to_string(revision);
                const Inputs images{read_dll(directory, id + "/main"), peer};
                const auto satellite = read_dll(directory, id + "/satellite");
                int calls = 0;
                LoadEvents events;
                events.resolving.emplace_back([&](const ResolutionRequest& request) {
                    if (request.reference_rid != 0 ||
                        request.caller.find("LoopA, Version=1.0.0.1, Culture=neutral,") != 0 ||
                        request.assembly.find("LoopA.resources, Version=1.0.0.1, Culture=fr,") != 0) {
                        return Resolution{ResolutionDecision::Reject, {}};
                    }
                    ++calls;
                    if (preloaded) return Resolution{};
                    return Resolution{ResolutionDecision::Supply, satellite};
                });
                LoadContext compatible(events, VersionPolicy::ResolverCompatible);
                const bool missing = preloaded && revision == 0;
                if (missing) {
                    // Our eager graph rejects an unusable attachment at publication.
                    // Retry without it to check that misses are not cached.
                    CHECK(rejects(4, [&] { compatible.load(images, platform, {satellite}); }));
                }
                const Inputs initial = preloaded && !missing ? Inputs{satellite} : Inputs{};
                const auto root = compatible.load(images, platform, initial);
                for (int attempt = 0; attempt < 2; ++attempt) {
                    std::string title;
                    if (missing) {
                        CHECK(rejects(4, [&] { compatible.resolve_satellite(root, "fr"); }));
                        CHECK(rejects(4, [&] { compatible.resource(root, "Text", "fr"); }));
                        title = "missing";
                    } else {
                        // The reference ResourceManager selected fr. Only its
                        // request to the defining assembly is replayed here.
                        compatible.resolve_satellite(root, "fr");
                        compatible.resolve_satellite(root, "FR");
                        const auto value = compatible.get_resource(root, "Banner", u"Title", "fr");
                        CHECK(value && std::holds_alternative<std::string>(*value));
                        title = std::get<std::string>(*value);
                    }
                    std::string line;
                    CHECK(std::getline(oracle, line) && line == id + " " + title + " " + std::to_string(calls));
                    ++rows;
                }
                CHECK(compatible.unload() == 0);
                CHECK(rejects(2, [&] { compatible.resolve_satellite(root, "fr"); }));
                const auto fresh = compatible.load(images, platform);
                CHECK(rejects(4, [&] { compatible.resource(fresh, "Text", "fr"); }));
                if (!preloaded) {
                    compatible.resolve_satellite(fresh, "fr");
                    CHECK(calls == 2);
                }

                for (auto policy : {VersionPolicy::Exact, VersionPolicy::AllowHigherLoaded}) {
                    LoadContext strict(events, policy);
                    const bool accepted = spelling == "canonical" &&
                        (revision == 1 || (policy == VersionPolicy::AllowHigherLoaded && preloaded && revision > 1));
                    if (preloaded && !accepted) {
                        CHECK(rejects(4, [&] { strict.load(images, platform, {satellite}); }));
                    } else {
                        const auto handle = strict.load(images, platform, initial);
                        if (accepted) {
                            strict.resolve_satellite(handle, "fr");
                            CHECK(!strict.resource(handle, "Text", "fr").empty());
                        } else {
                            CHECK(rejects(4, [&] { strict.resolve_satellite(handle, "fr"); }));
                            CHECK(rejects(4, [&] { strict.resource(handle, "Text", "fr"); }));
                        }
                    }
                }
            }
        }
    }
    // Even a mixed-case, higher version must match the owner's flags and
    // the requested culture. A refused answer leaves no group behind.
    const Inputs images{read_dll(directory, "resolve-mixed-2/main"), peer};
    const auto valid = read_dll(directory, "resolve-mixed-2/satellite");
    auto bad_flags = valid;
    const novaclr::metadata::PeView pe(valid);
    const novaclr::metadata::Tables tables(pe);
    bad_flags[tables.offset(32, 1, 5) + 1] |= 1;  // AssemblyFlags.Retargetable
    auto reply = bad_flags;
    LoadEvents controls;
    controls.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Supply, reply};
    });
    LoadContext guarded(std::move(controls), VersionPolicy::ResolverCompatible);
    CHECK(rejects(4, [&] { guarded.load(images, platform, {bad_flags}); }));
    CHECK(rejects(4, [&] { guarded.load(images, platform,
        {valid, read_dll(directory, "resolve-canonical-1/satellite")}); }));
    const auto source = guarded.load(images, platform);
    CHECK(rejects(4, [&] { guarded.resolve_satellite(source, "fr"); }));
    reply = valid;
    CHECK(rejects(4, [&] { guarded.resolve_satellite(source, "de"); }));
    CHECK(rejects(4, [&] { guarded.resource(source, "Text", "fr"); }));
    guarded.resolve_satellite(source, "fr");
    CHECK(!guarded.resource(source, "Text", "fr").empty());

    std::string extra;
    CHECK(rows == 24 && !std::getline(oracle, extra) && oracle.eof());
    std::printf("NovaCLR: %zu explicit satellite binding rows match .NET\n", rows);
    return true;
}

bool test_async_satellites(const std::string& directory, const Bytes& peer) {
    std::vector<std::string> actual;
    const auto fixture = [&](const std::string& file) { return read_dll(directory, file); };
    for (const std::string side : {"early", "late"}) {
        const bool preload = side == "early";
        // Only the byte read runs on a worker. The owner remains responsible
        // for resolving, validating and publishing the returned image.
        auto pending = std::async(std::launch::async, fixture, side + "/satellite");
        const Inputs images{fixture(side + "/LoopA"), peer};
        Inputs satellites{fixture(side + "/language")};
        if (preload) satellites.push_back(pending.get());
        LoadEvents events;
        events.resolving.emplace_back([&](const ResolutionRequest& request) {
            if (!pending.valid() || request.reference_rid != 0 ||
                request.assembly.find("LoopA.resources, Version=1.0.0.0, Culture=sr-Cyrl,") != 0) {
                return Resolution{ResolutionDecision::Reject, {}};
            }
            actual.push_back(side + " resolve sr-Cyrl");
            return Resolution{ResolutionDecision::Supply, pending.get()};
        });
        LoadContext context(std::move(events));
        const auto root = context.load(images, platform, satellites);
        const auto before = context.get_resource(root, "Banner", u"Title", "sr-Cyrl-RS");
        CHECK(before && std::get<std::string>(*before) == side + (preload ? "-sR-cYrL" : "-sr"));
        context.resolve_satellite(root, "SR-cYRL");
        context.resolve_satellite(root, "sr-Cyrl");
        CHECK(!pending.valid());
        const auto raw = context.resource(root, "bAnNeR.SR-CYRL.RESOURCES", "sR-cYrL");
        CHECK(rejects(4, [&] { context.resource(root, "Banner.sr-Cyrl.resources", "sR-cYrL"); }));
        CHECK(rejects(4, [&] { context.resource(root, "bAnNeR.SR-CYRL.RESOURCES", "sr-Cyrl"); }));
        actual.push_back(side + " raw " + std::to_string(raw.size()));
        for (const auto* tag : {"sr-Cyrl", "sr-Cyrl-RS", "sr-Cyrl-RS-u-ca-gregory", "sr-Latn-RS"}) {
            for (const std::string key : {"Title", "Language", "Fallback", "mixedcase"}) {
                const std::u16string utf16(key.begin(), key.end());
                const auto value = context.get_resource(root, "Banner", utf16, tag);
                actual.push_back(side + " " + tag + " " + key + " " +
                                 (value ? std::get<std::string>(*value) : "-"));
            }
        }
        // A case-only duplicate fails before publication. A clean retry
        // on the same owner must still succeed.
        LoadContext candidate;
        const Inputs duplicates{fixture(side + "/satellite"), fixture("left/sr-Cyrl/LoopA.resources")};
        CHECK(rejects(4, [&] { candidate.load(images, platform, duplicates); }));
        const auto retry = candidate.load(images, platform, {duplicates.front()});
        CHECK(candidate.resource(retry, "bAnNeR.SR-CYRL.RESOURCES", "sR-cYrL") == raw);

        // The peer is also present. A reply for it must not be attached to
        // either module just because its culture matches the request.
        std::string reply = "wrong-owner";
        LoadEvents controls;
        controls.resolving.emplace_back([&](const ResolutionRequest&) {
            return Resolution{ResolutionDecision::Supply, fixture(side + "/" + reply)};
        });
        LoadContext guarded(std::move(controls));
        const auto primary = guarded.load(images, platform);
        const auto other = guarded.dependency(primary, 2);
        CHECK(rejects(4, [&] { guarded.resolve_satellite(primary, "sr-Cyrl"); }));
        CHECK(rejects(4, [&] { guarded.resource(other, "Text", "sR-cYrL"); }));
        reply = "wrong-version";
        CHECK(rejects(4, [&] { guarded.resolve_satellite(primary, "sr-Cyrl"); }));
        CHECK(rejects(4, [&] { guarded.resource(primary, "Text", "sR-cYrL"); }));
        reply = "satellite";
        guarded.resolve_satellite(primary, "sr-Cyrl");
        CHECK(guarded.resource(primary, "bAnNeR.SR-CYRL.RESOURCES", "sR-cYrL") == raw);
    }
    std::ifstream oracle(directory + "/async-satellites.txt");
    std::string line;
    for (const auto& observed : actual) {
        CHECK(std::getline(oracle, line) && line == observed);
    }
    CHECK(actual.size() == 35 && !std::getline(oracle, line) && oracle.eof());
    std::printf("NovaCLR: %zu satellite preload and deferred resolution rows match .NET\n", actual.size());
    return true;
}

bool test_resource_identity(const std::string& directory, const Bytes& peer) {
    const auto load_pack = [&](LoadContext& owner, const std::string& side) {
        Inputs satellites;
        for (const auto* culture : {"sr", "sr-Cyrl", "sr-Cyrl-RS", "sr-u-nu-latn"}) {
            satellites.push_back(read_dll(directory, side + "/" + culture + "/LoopA.resources"));
        }
        return owner.load({read_dll(directory, side + "/LoopA"), peer}, platform, satellites);
    };
    LoadContext left, right;
    const auto first = load_pack(left, "left");
    const auto second = load_pack(right, "right");
    CHECK(rejects(2, [&] { left.get_resource(second, "Banner", u"Title", "sr"); }));
    CHECK(rejects(4, [&] { left.resource(first, "Banner.sr-Cyrl.resources", "sr-Cyrl"); }));
    CHECK(!left.resource(first, "bAnNeR.SR-CYRL.RESOURCES", "sr-Cyrl").empty());

    std::ifstream oracle(directory + "/packs.txt");
    std::string side, base, tag, ascii, expected;
    size_t rows = 0;
    size_t ambiguous = 0;
    while (oracle >> side >> base >> tag >> ascii >> expected) {
        CHECK(side == (rows % 2 == 0 ? "left" : "right"));
        const auto& context = side == "left" ? left : right;
        const auto& module = side == "left" ? first : second;
        const std::u16string key(ascii.begin(), ascii.end());
        if (expected == "ambiguous") {
            CHECK(rejects(4, [&] { context.get_resource(module, base, key, tag); }));
            ++ambiguous;
        } else {
            const auto value = context.get_resource(module, base, key, tag);
            const auto actual = value ? std::get<std::string>(*value) : "-";
            if (actual != expected) {
                std::fprintf(stderr, "%s %s %s %s got %s expected %s\n", side.c_str(), base.c_str(),
                             tag.c_str(), ascii.c_str(), actual.c_str(), expected.c_str());
                return false;
            }
        }
        ++rows;
    }
    CHECK(oracle.eof() && rows == 90 && ambiguous == 2);
    CHECK(left.unload() == 0);
    CHECK(rejects(2, [&] { left.get_resource(first, "Banner", u"Title", "sr"); }));
    const auto recovered = right.get_resource(second, "Banner", u"Title", "sr-Cyrl-RS-u-nu-latn");
    CHECK(recovered && std::get<std::string>(*recovered) == "right-sr-Cyrl");
    std::printf("NovaCLR: %zu dual-context resource results match .NET\n", rows);
    return true;
}

bool test_satellite_keywords(const std::string& directory, const Inputs& cycle, const Bytes& fr) {
    const std::string calendar_first = "fr-CA-u-ca-gregory-nu-latn";
    const std::string numbers_first = "fr-CA-u-nu-latn-ca-gregory";
    const auto mixed_case = "FR-ca-U-NU-lAtN-CA-Gregory";
    std::vector<std::string> requests;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        requests.push_back(request.assembly);
        const auto& supplied = requests.size() == 1 ? calendar_first : numbers_first;
        return Resolution{ResolutionDecision::Supply, read_dll(directory, supplied + "/LoopA.resources")};
    });
    LoadContext context(std::move(events));
    const auto module = context.load(cycle, platform, {fr});
    const auto title = [&](const std::string& language) {
        return std::get<std::string>(context.get_resource(module, "Messages", u"Title", language).value());
    };
    CHECK(title(mixed_case) == "fr");
    CHECK(rejects(5, [&] { context.resolve_satellite(module, "fr-CA-u-ca-gregory-NU"); }));
    CHECK(rejects(5, [&] { context.resolve_satellite(module, "fr-CA-u-nu-latn-NU-arab"); }));
    CHECK(requests.empty());
    // Reversing the keywords changes the requested assembly. Reject the
    // wrong reply without publishing it, then allow the correct retry.
    CHECK(rejects(4, [&] { context.resolve_satellite(module, mixed_case); }));
    CHECK(title(mixed_case) == "fr" && title(calendar_first) == "fr");
    CHECK(rejects(4, [&] { context.resource(module, "Text", calendar_first); }));
    context.resolve_satellite(module, numbers_first);
    context.resolve_satellite(module, mixed_case);
    CHECK(requests.size() == 2 && requests.front() == requests.back());
    CHECK(requests.front().find(", Culture=" + numbers_first + ",") != std::string::npos);
    CHECK(title(mixed_case) == numbers_first && title(calendar_first) == "fr");
    CHECK(!context.resource(module, "Text", numbers_first).empty());
    CHECK(rejects(4, [&] { context.resource(module, "Text", mixed_case); }));
    return true;
}

bool test_keys(const std::string& directory, const Inputs& cycle, const Bytes& fr) {
    CHECK(test_satellite_keywords(directory, cycle, fr));
    LoadEvents events;
    std::vector<std::string> requests;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        requests.push_back(request.assembly);
        return Resolution{ResolutionDecision::Supply, read_dll(directory, "sl-SI-ROZAJ-BISKE-1994/LoopA.resources")};
    });
    LoadContext context(std::move(events));
    Inputs satellites{fr};
    for (const std::string language : {"fr-CA", "de", "zh-Hans", "zh-Hant", "fr-CA-FONIPA", "ca-ES-VALENCIA",
                                       "fr-CA-u-ca-gregory", "sl-SI-ROZAJ-BISKE-1994-u-nu-latn",
                                       "fr-CA-u-ca-gregory-nu-latn", "fr-CA-u-nu-latn-ca-gregory",
                                       "fr-CA-u-ca-islamic-civil", "sl-SI-ROZAJ-BISKE-1994-u-nu-latn-ca-islamic-civil",
                                       "sr", "sr-Cyrl", "sr-Cyrl-RS", "sr-Cyrl-RS-u-ca-gregory",
                                       "sr-Cyrl-RS-u-ca-gregory-nu-latn",
                                       "sl", "sl-SI", "sl-SI-ROZAJ", "sl-SI-ROZAJ-BISKE"}) {
        satellites.push_back(read_dll(directory, language + "/LoopA.resources"));
    }
    const auto module = context.load(cycle, platform, satellites);
    // Lookups only visit supplied sets. Explicit resolution uses the normalized tag once.
    const auto parent = context.get_resource(module, "Messages", u"Title", "SL-si-RoZaJ-bIsKe-1994");
    CHECK(parent && std::get<std::string>(*parent) == "sl-SI-ROZAJ-BISKE");
    CHECK(rejects(5, [&] { context.resolve_satellite(module, "sl-SI-rozaj-BISKE-ROZAJ"); }));
    CHECK(rejects(5, [&] { context.resolve_satellite(module, "fr-CA-u-ca-"); }));
    const auto extended = context.get_resource(module, "Messages", u"Title", "fr-CA-u-nu-latn");
    CHECK(extended && std::get<std::string>(*extended) == "fr");
    context.resolve_satellite(module, "fr-ca-U-CA-GREGORY");
    CHECK(requests.empty());
    context.resolve_satellite(module, "SL-si-RoZaJ-bIsKe-1994");
    context.resolve_satellite(module, "sl-SI-ROZAJ-BISKE-1994");
    CHECK(requests.size() == 1 && requests.front().find(", Culture=sl-SI-ROZAJ-BISKE-1994,") != std::string::npos);
    std::ifstream oracle(directory + "/keys.txt");
    std::string language, key_hex, expected;
    size_t count = 0;
    while (oracle >> language >> key_hex >> expected) {
        CHECK(key_hex.size() % 4 == 0);
        std::u16string key;
        for (size_t i = 0; i < key_hex.size(); i += 4) {
            const auto code = key_hex.substr(i + 2, 2) + key_hex.substr(i, 2);
            key.push_back(static_cast<char16_t>(std::stoul(code, nullptr, 16)));
        }
        if (language == "-") {
            language.clear();
        }
        const auto value = context.get_resource(module, "Messages", key, language);
        if (describe_resource(value) != expected) {
            std::fprintf(stderr, "mismatch %s/%s, got %s expected %s\n", language.c_str(),
                         key_hex.c_str(), describe_resource(value).c_str(), expected.c_str());
            return false;
        }
        ++count;
    }
    CHECK(oracle.eof() && count == 58 * 23 && requests.size() == 1);
    CHECK(rejects(4, [&] { context.get_resource(module, "MissingSet", u"Key", "fr-CA"); }));
    CHECK(describe_resource(context.get_resource(module, "Messages", u"NotSupported", "fr")) ==
          "decimal:12345,0,0,131072");
    // A malformed parent may not be silently skipped for the valid neutral set.
    CHECK(rejects(3, [&] { context.get_resource(module, "BrokenSet", u"Title", "fr-CA"); }));
    CHECK(rejects(3, [&] { context.get_resource(module, "bRokenSet", u"Title", "fr-CA"); }));
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title", "f!"); }));
    CHECK(rejects(5, [&] { context.get_resource(module, "Messages", u"Title", "fr-CA-test"); }));
    for (const auto* tag : {"fr-CA-fonipa-US", "fr-CA-123", "fr-CA-abcdefghi", "fr-fonipa",
                            "fr-CA-u", "fr-CA-u-ca", "fr-CA-u-ca-ab", "fr-CA-u-nu-abcdefghi",
                            "fr-u-nu-", "fr-Latn-u-nu-latn", "fr-CA-u-ca-gregory-ca-buddhist", "fr-CA-u-ca-islamic-civil-extra",
                            "fr-CA-u-ca-nu-latn", "fr-CA-u-ca-gregory-nu-", "fr-CA-u-ca-gregory-nu-ab",
                            "fr-CA-u-ca-islamic--civil", "fr-CA-u-ca-islamic-civil-", "fr-CA-u-nu-latn-more",
                            "fr-CA-u-nu-latn-ca-gregory-hc-h12", "fr-CA-u-nu-latn-ca-islamic-abcdefghi",
                            "fr-CA-u-co-phonebk", "fr-CA-u-ca-gregory-u-nu-latn", "fr-CA-u-ca-gregory-US",
                            "sl-SI-rozaj-BISKE-ROZAJ", "sl-SI-rozaj-biske-1994-fonipa-fonxsamp",
                            "sl-SI-rozaj-biske-", "sl-SI-rozaj-biske-u-co"}) {
        CHECK(rejects(5, [&] { context.get_resource(module, "Messages", u"Title", tag); }));
    }
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title", "fr-CA-fo!ipa"); }));
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title", "fr-CA-u-nu-la!n"); }));
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title", "fr-CA-u-ca-islamic-civ!l-nu-latn"); }));
    CHECK(rejects(4, [&] { context.resource(module, "Text", "fr-CA-u-nu-latn"); }));
    CHECK(rejects(4, [&] { context.resource(module, "Text", "fr-CA-FONXSAMP"); }));
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title", "sl-SI-rozaj-b!ske"); }));
    CHECK(rejects(4, [&] { context.resource(module, "Text", "sl-SI-ROZAJ-BISKE-1994-FONIPA"); }));
    const auto recovered = context.get_resource(module, "Messages", u"Title", "sl-SI-rozaj-biske");
    CHECK(recovered && std::get<std::string>(*recovered) == "sl-SI-ROZAJ-BISKE");
    CHECK(context.resource(module, "Messages.resources").size() > 100);
    const auto good = context.resource(module, "Messages.resources");
    const novaclr::metadata::ByteReader reader(good);
    const size_t version = 12 + reader.read32(8);
    const size_t entries = reader.read32(version + 4);
    const size_t hashes = (version + 12 + 7) & ~size_t{7};
    const size_t positions = hashes + entries * 4;
    const size_t data_offset = positions + entries * 4;
    for (size_t at : {size_t{0}, size_t{8}, hashes, positions, data_offset, data_offset + 4}) {
        auto invalid = good;
        invalid.at(at) ^= 1;
        CHECK(rejects(3, [&] { detail::ResourceReader(invalid).lookup(u"Title"); }));
    }
    auto oversized = good;
    oversized.at(version + 7) = 1;
    CHECK(rejects(7, [&] { detail::ResourceReader(oversized).lookup(u"Title"); }));
    auto truncated = good;
    truncated.pop_back();
    CHECK(rejects(3, [&] { detail::ResourceReader(truncated).lookup(u"世界🌏"); }));
    CHECK(context.get_resource(module, "Messages", u"Title", "fr-CA").has_value());
    CHECK(context.unload() == 0);
    CHECK(rejects(2, [&] { context.get_resource(module, "Messages", u"Title"); }));
    std::printf("NovaCLR: %zu ResourceManager lookups match .NET\n", count);
    return true;
}

bool test_typed_resources(const std::string& directory, const Inputs& cycle) {
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        return Resolution{ResolutionDecision::Supply, read_dll(directory, "it/LoopA.resources")};
    });
    LoadContext context(std::move(events));
    const auto root = context.load(cycle, platform);
    context.resolve_satellite(root, "it");
    std::ifstream oracle(directory + "/typed.txt");
    std::string name, expected;
    size_t count = 0;
    while (oracle >> name >> expected) {
        const std::u16string key(name.begin(), name.end());
        CHECK(describe_resource(context.get_resource(root, "Messages", key, "it-IT")) == expected);
        ++count;
    }
    CHECK(oracle.eof() && count == 10);
    auto saved = context.get_resource(root, "Messages", u"Stream", "it");
    const auto data = context.resource(root, "Messages.it.resources", "it");
    CHECK(context.unload() == 0 && describe_resource(saved) == "stream:002aff0a");

    // Locate each selected payload by its exact ResourceWriter type and bits.
    const auto corrupt = [&](std::u16string_view key, const Bytes& bytes, size_t at,
                             uint8_t replacement, int32_t status) {
        auto invalid = data;
        const auto it = std::search(invalid.begin(), invalid.end(), bytes.begin(), bytes.end());
        CHECK(it != invalid.end() && at < bytes.size());
        invalid.at(static_cast<size_t>(it - invalid.begin()) + at) = replacement;
        CHECK(rejects(status, [&] { detail::ResourceReader(invalid).lookup(key); }));
        return true;
    };
    const Bytes amount{14, 0xd2, 4, 0, 0, 0x44, 0x33, 0x22, 0x11, 0xea, 7, 0, 0, 0, 0, 28, 128};
    CHECK(corrupt(u"Amount", amount, 15, 29, 3));
    CHECK(corrupt(u"Amount", amount, 13, 1, 3));
    const Bytes start{15, 0, 0, 0, 0, 0, 0, 0, 0};
    CHECK(corrupt(u"Start", start, 8, 0x80, 5));
    CHECK(corrupt(u"Start", start, 8, 0x3f, 3));
    const Bytes stream{33, 4, 0, 0, 0, 0, 42, 255, 10};
    CHECK(corrupt(u"Stream", stream, 4, 0x80, 3));
    CHECK(corrupt(u"Stream", stream, 0, 63, 5));
    std::puts("NovaCLR: 10 Decimal, DateTime, TimeSpan and Stream results match .NET");
    return true;
}

// CLR AssemblyName.FullName displays an unsigned definition as a null token
// and omits zero flags. Keep every other part of the requested name intact.
std::string display_request(const ResolutionRequest& request) {
    auto name = request.assembly;
    constexpr std::string_view flags = ", Flags=0";
    if (name.size() >= flags.size() && name.compare(name.size() - flags.size(), flags.size(), flags) == 0) {
        name.resize(name.size() - flags.size());
    }
    const auto key = name.find(", PublicKey=null");
    if (key != name.npos && !request.reference_rid) {
        name.insert(key + 11, "Token");
    }
    return name;
}

bool test_events(const std::string& directory, const Inputs& cycle, const Bytes& fr) {
    std::vector<std::string> trace;
    for (const std::string mode : {"supply", "missing", "preloaded", "satellite"}) {
        trace.push_back(mode);
        LoadEvents events;
        bool valid = true;
        events.resolving.emplace_back([&](const ResolutionRequest& request) {
            valid &= request.caller == "LoopA, Version=1.0.0.0, Culture=neutral, PublicKey=null, Flags=0";
            valid &= request.reference_rid == (mode == "satellite" ? 0u : 2u);
            trace.push_back("first " + display_request(request));
            return Resolution{};
        });
        events.resolving.emplace_back([&](const ResolutionRequest& request) {
            trace.push_back("second " + display_request(request));
            if (mode == "supply") {
                return Resolution{ResolutionDecision::Supply, cycle[1]};
            }
            if (mode == "satellite" && request.assembly.find(", Culture=fr,") != request.assembly.npos) {
                return Resolution{ResolutionDecision::Supply, fr};
            }
            return Resolution{};
        });
        events.resolving.emplace_back([&](const ResolutionRequest&) {
            trace.push_back("last");
            return Resolution{};
        });
        events.unloading.emplace_back([&] { trace.push_back("unload"); });
        LoadContext context(std::move(events));
        if (mode == "missing") {
            CHECK(rejects(4, [&] { context.load({cycle[0]}, platform); }));
            trace.push_back("missing dependency");
        } else {
            const auto root = context.load(mode == "supply" ? Inputs{cycle[0]} : cycle, platform);
            if (mode == "satellite") {
                context.resolve_satellite(root, "fr");
                context.resolve_satellite(root, "FR");
                trace.push_back(hex(context.resource(root, "Text", "fr")));
                CHECK(rejects(4, [&] { context.resolve_satellite(root, "es"); }));
                trace.push_back("missing dependency");
            } else {
                const auto type = context.resolve(root, "Cycle.LoopA");
                std::string result = "return";
                for (int32_t x : {2, 3}) {
                    int32_t out = 0;
                    CHECK(context.invoke_i32(type, "Run", "i32(i32)", &x, 1, out) == 0);
                    result += " " + std::to_string(out);
                }
                trace.push_back(result);
            }
        }
        CHECK(valid && context.unload() == 0 && context.unload() == 0);
    }
    std::ifstream oracle(directory + "/events.txt");
    std::string expected;
    for (const auto& line : trace) {
        if (!std::getline(oracle, expected) || expected != line) {
            std::fprintf(stderr, "event: %s, expected: %s\n", line.c_str(), expected.c_str());
            return false;
        }
    }
    CHECK(!std::getline(oracle, expected) && oracle.eof() && trace.size() == 22);
    std::puts("NovaCLR: 22 AssemblyLoadContext event and outcome lines match .NET");
    return true;
}

bool test_event_failures(const std::string& directory, const Inputs& cycle, const Bytes& fr) {
    LoadContext* active = nullptr;
    AssemblyHandle root;
    TypeHandle type;
    bool valid = true;
    int trailing = 0;
    int notifications = 0;
    const auto reentry_denied = [&] {
        int32_t out = -1;
        return active->unload() == 8 && rejects(8, [&] { active->load(cycle, platform); }) &&
               rejects(8, [&] { active->resolve_satellite(root, "fr"); }) &&
               rejects(8, [&] { active->dependency(root, 2); }) &&
               active->invoke_i32(type, "Run", "i32(i32)", nullptr, 0, out) == 8 && out == -1;
    };
    LoadEvents events;
    Resolution reply;
    bool fail = true;
    Inputs original{cycle[0]};
    auto framework = platform;
    Inputs satellites{fr};
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        valid &= reentry_denied();
        if (fail) {
            throw 1;
        }
        original.clear();
        satellites.clear();
        framework.clear();
        return reply;
    });
    events.resolving.emplace_back([&](const ResolutionRequest&) { ++trailing; return Resolution{}; });
    events.unloading.emplace_back([&] {
        valid &= reentry_denied();
        throw 1;
    });
    events.unloading.emplace_back([&] { ++notifications; });
    LoadContext context(std::move(events));
    active = &context;
    const auto load_one = [&] { context.load({cycle[0]}, platform); };
    CHECK(rejects(6, load_one));
    fail = false;
    reply = {ResolutionDecision::Reject, {}};
    CHECK(rejects(4, load_one));
    reply = {ResolutionDecision::Supply, {}};
    CHECK(rejects(3, load_one));
    reply.image = {0};
    CHECK(rejects(3, load_one));
    reply.image = read_dll(directory, "OtherPeer");
    CHECK(rejects(4, load_one));
    reply.image = read_dll(directory, "WrongPeerVersion");
    CHECK(rejects(4, load_one));
    CHECK(context.unload() == 0 && notifications == 0 && trailing == 0);
    reply.image = cycle[1];
    original = {cycle[0]};
    satellites = {fr};
    framework = platform;
    root = context.load(original, framework, satellites);
    CHECK(original.empty() && satellites.empty() && framework.empty());
    type = context.resolve(root, "Cycle.LoopA");
    CHECK(!context.resource(root, "Text", "fr").empty());
    CHECK(rejects(2, [&] { context.resolve_satellite(root, ""); }));
    reply.image = fr;
    CHECK(rejects(4, [&] { context.resolve_satellite(root, "de"); }));
    reply.image = read_dll(directory, "de/LoopA.resources");
    context.resolve_satellite(root, "de");
    CHECK(std::get<std::string>(*context.get_resource(root, "Messages", u"Title", "de-CH")) == "de");
    CHECK(context.unload() == 6 && valid && notifications == 1 && trailing == 0);
    CHECK(rejects(2, [&] { context.resolve_satellite(root, "de"); }));
    const auto fresh = context.load(cycle, platform);
    CHECK(rejects(2, [&] { context.describe(type); }));
    CHECK(rejects(4, [&] { context.resource(fresh, "Text", "de"); }));
    CHECK(context.unload() == 6 && context.unload() == 0 && valid && notifications == 2);
    return true;
}

std::string metadata_version(const Bytes& bytes, bool reference) {
    const novaclr::metadata::PeView pe(bytes);
    const novaclr::metadata::Tables tables(pe);
    std::string text;
    for (size_t i = 0; i < 4; ++i) {
        if (i) {
            text += '.';
        }
        text += std::to_string(reference ? tables.get(35, 2, i) : tables.get(32, 1, i + 1));
    }
    return text;
}

bool test_versions(const std::string& directory) {
    std::ifstream oracle(directory + "/versions.txt");
    std::string expected;
    size_t lines = 0;
    const auto compare = [&](const std::string& actual) {
        ++lines;
        if (!std::getline(oracle, expected) || actual != expected) {
            std::fprintf(stderr, "version line %zu: %s, expected %s\n", lines, actual.c_str(), expected.c_str());
            return false;
        }
        return true;
    };
    for (const std::string scenario : {"same", "major", "minor", "build", "revision", "forward",
                                       "low-major", "low-minor", "low-build", "low-revision"}) {
        const auto caller = read_dll(directory, scenario + "/LoopA");
        const auto peer = read_dll(directory, scenario + "/LoopB");
        const bool forward = scenario == "forward";
        const Inputs images = forward ? Inputs{read_dll(directory, "forward/LoopFacade"), caller, peer} :
                                        Inputs{caller, peer};
        const auto available = metadata_version(peer, false);
        const auto requested = metadata_version(caller, true);
        CHECK(compare(scenario + " " + available + " " + requested));
        LoadContext strict;
        if (scenario != "same") {
            CHECK(rejects(4, [&] { strict.load(images, platform); }));
        } else {
            strict.load(images, platform);
        }

        std::vector<std::string> events;
        LoadEvents callbacks;
        for (const std::string handler : {"first ", "second "}) {
            callbacks.resolving.emplace_back([&, handler](const ResolutionRequest& request) {
                events.emplace_back(handler + display_request(request));
                return Resolution{};
            });
        }
        LoadContext loader(std::move(callbacks), VersionPolicy::AllowHigherLoaded);
        if (scenario.find("low-") == 0) {
            CHECK(rejects(4, [&] { loader.load(images, platform); }));
            CHECK(events.size() == 2);
            for (const auto& event : events) {
                CHECK(compare(event));
            }
            // The oracle's managed exception corresponds to our missing bind.
            CHECK(compare("FileNotFoundException"));
            loader.load({read_dll(directory, "same/LoopA"), peer}, platform);
            CHECK(events.size() == 2 && loader.unload() == 0);
            continue;
        }
        const auto root = loader.load(images, platform);
        const auto dependency = loader.dependency(root, forward ? 1 : 2);
        const auto implementation = loader.describe(loader.resolve(dependency, "Cycle.LoopB"));
        const auto entry = loader.resolve(root, forward ? "Cycle.LoopB" : "Cycle.LoopA");
        if (forward) {
            CHECK(loader.describe(entry).mvid == implementation.mvid);
        }
        CHECK(implementation.assembly == "LoopB, Version=" + available +
              ", Culture=neutral, PublicKey=null, Flags=0");
        int32_t input = 9;
        int32_t out = 0;
        CHECK(loader.invoke_i32(entry, "Run", "i32(i32)", &input, 1, out) == 0);
        CHECK(compare("bound " + display_request({{}, implementation.assembly, 0}) + " " +
                      hex(Bytes(implementation.mvid.begin(), implementation.mvid.end())) + " " +
                      std::to_string(out)));
        CHECK(events.empty() && loader.unload() == 0);
    }
    CHECK(lines == 28 && !std::getline(oracle, expected) && oracle.eof());

    // A resolver cannot replace a conflicting cached module or use a higher
    // version on its first supply. The policy applies only to cached modules.
    size_t offers = 0;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest&) {
        ++offers;
        return Resolution{ResolutionDecision::Supply, read_dll(directory, "major/LoopB")};
    });
    LoadContext guarded(std::move(events), VersionPolicy::AllowHigherLoaded);
    const auto fixture = [&](const std::string& name) { return read_dll(directory, name); };
    CHECK(rejects(4, [&] { guarded.load({fixture("low-major/LoopA"), fixture("low-major/LoopB")}, platform); }));
    CHECK(rejects(4, [&] { guarded.load({fixture("major/LoopA")}, platform); }));
    CHECK(offers == 2);
    for (const auto* bad : {"DifferentKey", "DifferentCulture"}) {
        CHECK(rejects(4, [&] { guarded.load({fixture(bad), fixture("major/LoopB")}, platform); }));
        CHECK(offers == 2);
    }
    CHECK(rejects(4, [&] { guarded.load({fixture("major/LoopA"), fixture("major/LoopB")},
                                       {"System.Runtime, Version=11.0.0.0, Culture=neutral, PublicKeyToken=b03f5f7f11d50a3a, Flags=0"}); }));
    CHECK(offers == 2);
    std::puts("NovaCLR: 10 loaded-version scenarios, 28 identity, event and outcome lines match .NET");
    return true;
}

bool test_resolver_versions(const std::string& directory) {
    const auto fixture = [&](const std::string& name) { return read_dll(directory, name); };
    std::vector<std::string> trace;
    for (const std::string scenario : {"same", "major", "minor", "build", "revision", "low-major",
                                       "low-minor", "low-build", "low-revision", "wrong-name", "case",
                                       "case-cache", "shared", "shared-low", "shared-same-low"}) {
        trace.push_back(scenario);
        const bool shared = scenario.find("shared") == 0;
        const bool mixed_case = scenario == "case" || scenario == "case-cache";
        Inputs modules;
        if (shared) {
            modules.push_back(fixture(scenario == "shared-same-low" ? "high/LoopFacade" : "forward/LoopFacade"));
            modules.push_back(fixture(scenario == "shared" ? "same/LoopA" : "low-major/LoopA"));
        } else if (mixed_case) {
            modules.push_back(fixture("MixedCasePeer"));
        } else {
            modules.push_back(fixture(scenario == "wrong-name" ? "LoopA" : scenario + "/LoopA"));
        }
        const auto peer = fixture(scenario == "shared-same-low" ? "low-major/LoopB" :
                                  shared || mixed_case ? "revision/LoopB" :
                                  scenario == "wrong-name" ? "OtherPeer" : scenario + "/LoopB");
        bool supplied = scenario == "case-cache";
        if (supplied) {
            modules.push_back(peer);
        }
        LoadEvents handlers;
        handlers.resolving.emplace_back([&](const ResolutionRequest& request) {
            trace.push_back("first " + display_request(request));
            return Resolution{};
        });
        handlers.resolving.emplace_back([&](const ResolutionRequest& request) {
            trace.push_back("second " + display_request(request));
            if (supplied) {
                return Resolution{};
            }
            supplied = true;
            return Resolution{ResolutionDecision::Supply, peer};
        });
        handlers.resolving.emplace_back([&](const ResolutionRequest&) {
            trace.push_back("last");
            return Resolution{};
        });
        LoadContext loader(std::move(handlers), VersionPolicy::ResolverCompatible);
        if (scenario == "wrong-name" || scenario == "shared-low") {
            CHECK(rejects(4, [&] { loader.load(modules, platform); }));
            trace.push_back(scenario == "wrong-name" ? "FileLoadException" : "FileNotFoundException");
            CHECK(supplied && loader.unload() == 0);
            continue;
        }
        const auto root = loader.load(modules, platform);
        const auto implementation = loader.dependency(root, shared ? 1 : 2);
        const auto caller = shared ? loader.dependency(implementation, 2) : root;
        const auto peer_type = loader.resolve(implementation, "Cycle.LoopB");
        const auto actual = loader.describe(peer_type);
        CHECK(loader.describe(loader.resolve(loader.dependency(caller, 2), "Cycle.LoopB")).mvid == actual.mvid);
        if (shared) {
            const auto forwarded = loader.resolve(root, "Cycle.LoopB");
            CHECK(loader.describe(forwarded).mvid == actual.mvid);
            if (scenario == "shared") {
                int32_t input = 8;
                int32_t result = 0;
                CHECK(loader.invoke_i32(forwarded, "Run", "i32(i32)", &input, 1, result) == 0);
                trace.push_back("forward " + std::to_string(result));
            }
        }
        const auto type = loader.resolve(caller, "Cycle.LoopA");
        std::string line = "bound " + display_request({{}, actual.assembly, 0}) + " " +
                           hex(Bytes(actual.mvid.begin(), actual.mvid.end()));
        for (int32_t input : {9, 10}) {
            int32_t out = 0;
            CHECK(loader.invoke_i32(type, "Run", "i32(i32)", &input, 1, out) == 0);
            line += " " + std::to_string(out);
        }
        trace.push_back(std::move(line));
        CHECK(loader.unload() == 0);
    }
    std::ifstream oracle(directory + "/supplies.txt");
    std::string expected;
    for (const auto& line : trace) {
        if (!std::getline(oracle, expected) || expected != line) {
            std::fprintf(stderr, "resolver: %s, expected %s\n", line.c_str(), expected.c_str());
            return false;
        }
    }
    CHECK(trace.size() == 62 && !std::getline(oracle, expected) && oracle.eof());

    // Deliberate restrictions on resolver privileges and generation lifetime.
    const auto higher = fixture("revision/LoopB");
    size_t requests = 0;
    LoadEvents handlers;
    handlers.resolving.emplace_back([&](const ResolutionRequest&) {
        ++requests;
        return Resolution{ResolutionDecision::Supply, higher};
    });
    LoadContext guarded(std::move(handlers), VersionPolicy::ResolverCompatible);
    CHECK(rejects(4, [&] { guarded.load({fixture("DifferentCulture")}, platform); }));
    CHECK(rejects(4, [&] { guarded.load({fixture("DifferentKey")}, platform); }));
    CHECK(requests == 2);
    const auto caller = fixture("MixedCasePeer");
    const auto first = guarded.load({caller}, platform);
    CHECK(requests == 3 && guarded.unload() == 0);
    const auto next = guarded.load({caller}, platform);
    CHECK(requests == 4 && rejects(2, [&] { guarded.dependency(first, 2); }));
    CHECK(guarded.describe(guarded.resolve(next, "Cycle.LoopA")).type_rid == 2);
    CHECK(guarded.unload() == 0);
    std::puts("NovaCLR: 15 first-resolver scenarios, 62 identity, event and outcome lines match .NET");
    return true;
}

bool test_repeated_share(const std::string& directory) {
    const auto caller = read_dll(directory, "paired/LoopA");
    const auto peer = read_dll(directory, "LoopB");
    const Inputs pair{peer, read_dll(directory, "LoopA")};
    LoadContext source, duplicate;
    const auto original = source.load(pair, platform);
    const auto other = duplicate.load(pair, platform);
    const auto peer_type = source.resolve(original, "Cycle.LoopB");
    CHECK(!source.same_type(peer_type, duplicate, duplicate.resolve(other, "Cycle.LoopB")));

    std::vector<std::string> trace;
    enum class Response { Different, Supply, Same };
    Response response = Response::Different;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        trace.push_back(display_request(request));
        if (request.reference_rid == 3) {
            if (response == Response::Different) return Resolution{ResolutionDecision::Share, {}, other};
            if (response == Response::Supply) return Resolution{ResolutionDecision::Supply, peer};
        }
        return Resolution{ResolutionDecision::Share, {}, original};
    });
    LoadContext reader(events, VersionPolicy::ResolverCompatible);
    for (Response rejected : {Response::Different, Response::Supply}) {
        response = rejected;
        trace.clear();
        CHECK(rejects(4, [&] { reader.load({caller}, platform); }) && trace.size() == 2);
    }

    response = Response::Same;
    for (auto policy : {VersionPolicy::Exact, VersionPolicy::AllowHigherLoaded}) {
        LoadContext strict(events, policy);
        CHECK(rejects(4, [&] { strict.load({caller}, platform); }));
    }
    trace.clear();
    const auto root = reader.load({caller}, platform);
    const auto forwarded = reader.resolve(root, "Cycle.LoopB");
    CHECK(reader.same_type(forwarded, source, peer_type));
    for (uint32_t rid : {2u, 3u}) {
        const auto target = reader.resolve(reader.dependency(root, rid), "Cycle.LoopB");
        CHECK(reader.same_type(target, source, peer_type));
    }
    const auto mvid = reader.describe(forwarded).mvid;
    std::string bound = "bound " + hex(Bytes(mvid.begin(), mvid.end()));
    const auto type = reader.resolve(root, "Cycle.LoopA");
    CHECK(source.unload() == 0);
    for (int32_t input : {9, 10}) {
        int32_t result = 0;
        CHECK(reader.invoke_i32(type, "Run", "i32(i32)", &input, 1, result) == 0);
        bound += " " + std::to_string(result);
    }
    trace.push_back(std::move(bound));
    std::ifstream oracle(directory + "/paired.txt");
    std::string expected;
    for (const auto& line : trace) {
        CHECK(std::getline(oracle, expected) && expected == line);
    }
    CHECK(trace.size() == 3 && !std::getline(oracle, expected) && oracle.eof());
    CHECK(reader.unload() == 0 && duplicate.unload() == 0);
    return true;
}

bool test_cycles_and_resources(const std::string& directory) {
    const auto fixture = [&](const std::string& name) { return read_dll(directory, name); };
    const Inputs cycle{fixture("LoopA"), fixture("LoopB")};
    const auto fr = fixture("fr/LoopA.resources");
    CHECK(test_events(directory, cycle, fr));
    CHECK(test_versions(directory));
    CHECK(test_resolver_versions(directory));
    CHECK(test_repeated_share(directory));
    CHECK(test_event_failures(directory, cycle, fr));
    CHECK(test_typed_resources(directory, cycle));
    CHECK(test_resource_identity(directory, cycle[1]));
    CHECK(test_async_satellites(directory, cycle[1]));
    CHECK(test_satellite_bindings(directory));
    CHECK(test_keys(directory, cycle, fr));
    LoadContext context;
    CHECK(rejects(4, [&] { context.load({cycle[0]}, platform); }));
    CHECK(rejects(4, [&] { context.load(cycle, platform, {fixture("WrongVersion")}); }));
    CHECK(rejects(4, [&] { context.load(cycle, platform, {fixture("Orphan")}); }));
    CHECK(rejects(4, [&] { context.load(cycle, platform, {fr, fr}); }));
    CHECK(rejects(4, [&] { context.load(cycle, platform, {fixture("Duplicate")}); }));
    CHECK(rejects(3, [&] { context.load(cycle, platform, {fixture("Broken")}); }));
    CHECK(rejects(3, [&] { context.load(cycle, platform, {fixture("Overlap")}); }));
    CHECK(rejects(5, [&] { context.load(cycle, platform, {fixture("External")}); }));
    CHECK(rejects(5, [&] { context.load(cycle, platform, {cycle[0]}); }));
    auto corrupt = fr;
    {
        const novaclr::metadata::PeView pe(corrupt);
        const novaclr::metadata::ByteReader bytes(corrupt);
        const size_t at = pe.cli().offset + 24;
        const size_t prefix = pe.map_rva(bytes.read32(at), at, "fixture RVA").offset;
        corrupt.at(prefix + 3) = 0xff;
    }
    CHECK(rejects(3, [&] { context.load(cycle, platform, {corrupt}); }));

    const auto a = context.load(cycle, platform, {fr, fixture("de/LoopA.resources")});
    const auto b = context.dependency(a, 2);
    const auto type = context.resolve(context.dependency(b, 2), "Cycle.LoopA");
    std::ifstream oracle(directory + "/expected.txt");
    std::string name;
    size_t runs = 0;
    size_t resources = 0;
    while (oracle >> name) {
        if (name == "run") {
            int32_t x = 0;
            int32_t expected = 0;
            int32_t result = -1;
            CHECK(oracle >> x >> expected);
            CHECK(context.invoke_i32(type, "Run", "i32(i32)", &x, 1, result) == 0);
            CHECK(result == expected);
            ++runs;
        } else {
            std::string expected;
            CHECK(oracle >> expected);
            const auto& module = name == "LoopB" ? b : a;
            const std::string culture = name == "LoopA" || name == "LoopB" ? "" : name;
            CHECK(hex(context.resource(module, "Text", culture)) == expected);
            CHECK(context.resource(module, "Empty", culture).empty());
            ++resources;
        }
    }
    CHECK(oracle.eof() && runs == 4 && resources == 4);
    CHECK(rejects(4, [&] { context.resource(a, "text"); }));
    CHECK(rejects(4, [&] { context.resource(b, "Text", "fr"); }));
    CHECK(rejects(4, [&] { context.resource(a, "Text", "fr-CA"); }));
    LoadContext other;
    const auto other_root = other.load(cycle, platform);
    CHECK(rejects(2, [&] { other.resource(a, "Text", "fr"); }));
    CHECK(rejects(4, [&] { other.resource(other_root, "Text", "fr"); }));
    bool denied = false;
    std::thread foreign([&] {
        denied = rejects(8, [&] { context.resource(a, "Text"); });
    });
    foreign.join();
    CHECK(denied);
    const Bytes saved = context.resource(a, "Text", "fr");
    CHECK(context.unload() == 0);
    CHECK(!saved.empty() && rejects(2, [&] { context.resource(a, "Text"); }));
    std::puts("NovaCLR: 4 cyclic call results and 4 resource sets match .NET");
    return true;
}

bool run(const std::string& directory, const std::string& alternative) {
    const auto fixture = [&](const std::string& name) { return read_dll(directory, name); };
    const Bytes facade = fixture("Facade");
    const Bytes relay = fixture("Relay");
    const Bytes impl = fixture("Impl");
    const Bytes other = read_dll(alternative, "Impl");
    const Inputs chain{facade, impl, relay};
    const Inputs second{facade, relay, other};
    LoadContext left;
    LoadContext right;
    CHECK(rejects(2, [&] { left.load({}, platform); }));
    CHECK(rejects(3, [&] { left.load({facade, impl, Bytes{0}}, platform); }));
    CHECK(rejects(4, [&] { left.load({facade, relay}, platform); }));
    CHECK(rejects(4, [&] { left.load({fixture("WrongVersion"), impl}, platform); }));
    CHECK(rejects(4, [&] { left.load({fixture("CycleA"), fixture("CycleB")}, {}); }));
    CHECK(rejects(4, [&] { left.load({facade, relay, impl, other}, platform); }));
    CHECK(rejects(4, [&] { left.load({impl, relay}, platform); }));
    CHECK(rejects(4, [&] { left.load(chain, {}); }));
    CHECK(rejects(4, [&] { left.load(chain, {platform.front() + "0"}); }));

    // All caller storage backing the first load is destroyed at the semicolon.
    const AssemblyHandle root = left.load(Inputs(chain), platform);
    const AssemblyHandle root2 = right.load(second, platform);
    CHECK(rejects(8, [&] { left.load(chain, platform); }));
    const auto target = left.dependency(left.dependency(root, 1), 1);
    CHECK(rejects(5, [&] { left.dependency(target, 1); }));
    CHECK(rejects(2, [&] { left.dependency(target, 0); }));
    const auto first = left.resolve(root, "Example.Outer+Inner");
    const auto next = right.resolve(root2, "Example.Outer+Inner");
    const auto a = left.describe(first);
    const auto b = right.describe(next);
    CHECK(a.assembly == b.assembly && a.mvid != b.mvid && a.type_rid != b.type_rid);

    // Transitive forwarding requires collecting the implementation before
    // checking the facade. A handler may not override an occupied simple name.
    std::vector<std::string> requests;
    LoadEvents events;
    events.resolving.emplace_back([&](const ResolutionRequest& request) {
        const auto name = request.assembly.substr(0, request.assembly.find(','));
        requests.push_back(name);
        if (name == "CycleB" || name == "Relay" || name == "Impl") {
            return Resolution{ResolutionDecision::Supply, fixture(name)};
        }
        return Resolution{};
    });
    LoadContext dynamic(std::move(events));
    CHECK(rejects(4, [&] { dynamic.load({impl, facade}, platform); }));
    CHECK(rejects(4, [&] { dynamic.load({fixture("WrongVersion"), impl}, platform); }));
    CHECK(rejects(4, [&] { dynamic.load(chain, {platform.front() + "0"}); }));
    CHECK(requests.empty());
    for (const auto* name : {"WrongVersion", "WrongCulture", "WrongKey", "CycleA"}) {
        CHECK(rejects(4, [&] { dynamic.load({fixture(name)}, platform); }));
    }
    CHECK(requests == std::vector<std::string>({"Impl", "Impl", "Impl", "CycleB"}));
    requests.clear();
    const auto forwarded = dynamic.load({facade}, platform);
    CHECK(requests == std::vector<std::string>({"Relay", "Impl"}));
    CHECK(dynamic.describe(dynamic.resolve(forwarded, "Example.Outer+Inner")).mvid == a.mvid);
    CHECK(dynamic.unload() == 0);
    CHECK(left.describe(left.resolve(target, "Example.Outer+Inner")).mvid == a.mvid);
    CHECK(rejects(2, [&] { right.resolve(root, "Example.Outer"); }));
    CHECK(rejects(2, [&] { left.describe(next); }));
    CHECK(rejects(4, [&] { left.resolve(target, "Example.OnlyInAlternative"); }));
    CHECK(left.unload() == 0);
    CHECK(rejects(2, [&] { left.describe(first); }));
    CHECK(rejects(2, [&] { left.dependency(root, 1); }));
    const auto again = left.load(second, platform);
    CHECK(rejects(2, [&] { left.describe(first); }));
    CHECK(rejects(2, [&] { left.resolve(root, "Example.Outer"); }));
    CHECK(left.describe(left.resolve(again, "Example.Outer+Inner")).mvid == b.mvid);
    CHECK(right.describe(next).mvid == b.mvid);

    const auto owner = left.resolve(again, "Example.Outer");
    const int32_t arg = 5;
    int32_t out = -1;
    InvocationError error{};
    CHECK(left.invoke_i32(owner, "Indirect", "i32(i32)", &arg, 1, out, 100, 4, &error) == 5);
    CHECK(out == -1 && error.mvid == b.mvid && error.token != 0);
    CHECK(right.invoke_i32(owner, "Apply", "i32(i32)", &arg, 1, out) == 2 && out == -1);
    bool refused = false;
    std::thread foreign([&] {
        refused = left.invoke_i32(owner, "Apply", "i32(i32)", &arg, 1, out) == 8 &&
                  left.unload() == 8 && rejects(8, [&] { left.describe(owner); });
    });
    foreign.join();
    CHECK(refused && out == -1);
    CHECK(left.invoke_i32(owner, "Apply", "i32(i32)", &arg, 1, out) == 0 && out == 16);
    CHECK(left.unload() == 0);
    CHECK(left.invoke_i32(owner, "Apply", "i32(i32)", &arg, 1, out) == 2 && out == 16);

    bool passed[2]{};
    const auto check_parallel = [&](size_t index, const Inputs& inputs, const TypeLocation& expected) {
        try {
            LoadContext isolated;
            const auto assembly = isolated.load(inputs, platform);
            const auto type = isolated.resolve(assembly, "Example.Outer+Inner");
            passed[index] = isolated.describe(type).mvid == expected.mvid;
        } catch (const ParseError&) {
            passed[index] = false;
        }
    };
    std::thread worker([&] { check_parallel(0, chain, a); });
    check_parallel(1, second, b);
    worker.join();
    CHECK(passed[0] && passed[1]);
    std::puts("NovaCLR load contexts: closure, external identities, isolation and unload OK");
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        return argc == 4 && run(argv[1], argv[2]) && test_cycles_and_resources(argv[3]) ? 0 : 1;
    } catch (const ParseError& error) {
        std::fprintf(stderr, "%d at %zu: %s\n", error.status, error.offset, error.reason);
        return 1;
    }
}
