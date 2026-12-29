// Strict caller input and explicitly selected implementation-image flags.
#include "metadata/image.h"
#include "metadata/user_string.h"

#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
using namespace novaclr::metadata;
constexpr uint32_t literal = 0x70000001;

void check(bool ok) {
    if (!ok) throw std::runtime_error("unexpected #US result");
}

template<class Fn>
void reject(int32_t status, size_t offset, Fn fn) {
    try {
        fn();
    } catch (const ParseError& e) {
        check(e.status == status && e.offset == offset);
        return;
    }
    throw std::runtime_error("invalid #US entry accepted");
}

void verify(std::u16string text, uint8_t flag, bool cli, bool control) {
    std::vector<uint8_t> bytes{0, static_cast<uint8_t>(1 + 2 * text.size())};
    for (auto unit : text) {
        bytes.push_back(static_cast<uint8_t>(unit));
        bytes.push_back(static_cast<uint8_t>(unit >> 8));
    }
    bytes.push_back(flag);
    const UserStringHeap heap(bytes, {0, bytes.size()});
    const auto at = bytes.size() - 1;
    if (cli) {
        check(heap.read(literal, 91) == text);
        check(heap.payload(literal, 91).size == text.size() * 2 + 1);
    } else {
        reject(3, at, [&] { heap.read(literal, 91); });
        reject(3, at, [&] { heap.payload(literal, 91); });
    }
    if (control) check(heap.read_with_control_flags(literal, 91, text.size()) == text);
    else reject(3, at, [&] { heap.read_with_control_flags(literal, 91, text.size()); });
    reject(3, 91, [&] { heap.read_with_control_flags(0x71000001, 91, text.size()); });
    if (!text.empty())
        reject(7, 1, [&] { heap.read_with_control_flags(literal, 91, text.size() - 1); });
}

void truncated(std::vector<uint8_t> bytes, size_t at) {
    const UserStringHeap heap(bytes, {0, bytes.size()});
    reject(3, at, [&] { heap.read(literal, 91); });
    reject(3, at, [&] { heap.read_with_control_flags(literal, 91, 10); });
}

void run() {
    verify(u"", 0, true, true);
    verify(u"A", 1, false, false);
    verify(u"A", 2, false, false);
    verify(u"-", 0, false, true);
    verify(u"'", 0, false, true);
    verify(u"'-", 1, true, false);
    verify(u"-", 2, false, false);
    verify(u"\u0080", 0, true, false);
    verify(u"\u00ff", 1, true, true);
    verify(u"\u0100-", 0, false, false);
    verify(u"\u0100-", 1, true, true);
    verify({0, u'X', 0xd800, 0}, 1, true, true);
    for (unsigned i = 0; i < 128; ++i) {
        const bool marked = (i > 0 && i <= 8) || (i >= 14 && i <= 31) || i == 127;
        const bool strict = marked || i == 39 || i == 45;
        for (uint8_t flag = 0; flag < 2; ++flag)
            verify({static_cast<char16_t>(i)}, flag, strict == (flag != 0), marked == (flag != 0));
    }
    truncated({0, 0x80}, 1);
    truncated({0, 0xe0}, 1);
    truncated({0, 2, 0, 0}, 1);
    truncated({0, 3, 1, 0}, 2);
    truncated({0, 0x80, 3, 0, 0, 0}, 1);
}

// Optional join to user_string_flags/Probe.cs. Read the exact tokens at
// independently decoded sites, with the ordinary and implementation rules.
void corpus(const char* image, const char* sites) {
    std::ifstream binary(image, std::ios::binary);
    std::ifstream manifest(sites);
    check(binary.good() && manifest.good());
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(binary), {}};
    const PeView pe(data);
    const UserStringHeap heap(pe);
    std::string line;
    check(static_cast<bool>(std::getline(manifest, line)));
    std::set<uint32_t> used;
    std::set<uint32_t> differences;
    size_t rows = 0, rejected = 0;
    while (std::getline(manifest, line)) {
        std::istringstream input(line);
        uint32_t method, token, flag, punctuation;
        std::string offset, cli, observed;
        check(static_cast<bool>(input >> std::hex >> method >> offset >> token >> std::dec
                                      >> flag >> cli >> observed >> punctuation));
        check(method >> 24 == 6 && token >> 24 == 0x70 && flag <= 1 && punctuation <= 3);
        check(offset.rfind("IL_", 0) == 0 && observed == "True");
        const auto text = heap.read_with_control_flags(token, 0, 0x00ffffffu);
        used.insert(token);
        ++rows;
        if (cli == "True") {
            check(heap.read(token, 0) == text);
        } else {
            check(cli == "False" && !flag && punctuation != 0);
            try {
                heap.read(token, 0);
                throw std::runtime_error("ordinary caller rule changed");
            } catch (const ParseError& e) {
                check(e.status == 3 && std::string(e.reason) == "invalid #US terminal flag");
                differences.insert(token);
                ++rejected;
            }
        }
    }
    check(rows == 7017 && used.size() == 3424 && rejected == 461 && differences.size() == 375);
    std::cout << "PASS " << rows << " CoreLib ldstr sites, " << used.size() << " tokens, "
              << rejected << " original caller rejections, " << differences.size() << " distinct\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 1 || argc == 3);
        run();
        if (argc == 3) corpus(argv[1], argv[2]);
        std::cout << "PASS #US caller and control flags, length, budget, offsets and UTF-16\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    } catch (const novaclr::metadata::ParseError& error) {
        std::cerr << error.status << " " << error.reason << '\n';
    }
    return 1;
}
