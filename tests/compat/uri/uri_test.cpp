#include "bcl/net10/uri/uri.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using novaclr::bcl::net10::HttpUri;
using novaclr::bcl::net10::UriStatus;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

HttpUri::Text decode(std::string_view input, std::u16string& buffer) {
    if (input == "!") {
        return std::nullopt;
    }
    require(input.size() % 4 == 0, "invalid input length");
    while (!input.empty()) {
        unsigned code = 0;
        for (const auto c : input.substr(0, 4)) {
            const auto digit = std::string_view("0123456789ABCDEF").find(c);
            require(digit < 16, "invalid hex");
            code = code * 16 + static_cast<unsigned>(digit);
        }
        buffer.push_back(static_cast<char16_t>(code));
        input.remove_prefix(4);
    }
    return std::u16string_view(buffer);
}

std::string fields(const HttpUri& value) {
    return value.absolute_uri() + "\t" + value.scheme() + "\t" + value.user_info() +
        "\t" + value.host() + "\t" + std::to_string(value.port()) +
        (value.is_default_port() ? "\tTrue\t" : "\tFalse\t") + value.authority() +
        "\t" + value.absolute_path() + "\t" + value.query() + "\t" + value.fragment() +
        "\t" + value.path_and_query();
}

bool compare(std::string_view line, unsigned row) {
    const auto first = line.find('\t');
    require(first != line.npos, "missing base");
    const auto second = line.find('\t', first + 1);
    require(second != line.npos, "missing input");
    std::u16string base_storage, input_storage;
    const auto base = decode(line.substr(0, first), base_storage);
    const auto input = decode(line.substr(first + 1, second - first - 1), input_storage);
    const auto expected = line.substr(second + 1);

    HttpUri value;
    const HttpUri::Text sentinel = u"https://sentinel.test:9000/old?q#s";
    require(HttpUri::parse(base ? base : sentinel, value) == UriStatus::Success, "invalid base");
    const auto before = fields(value);
    const auto attempt = base ? HttpUri::try_create(value, input) : HttpUri::try_create(input);
    const auto status = base ? HttpUri::resolve(value, input, value) : HttpUri::parse(input, value);
    std::string actual;
    if (status == UriStatus::Success) {
        require(!attempt || fields(*attempt) == fields(value), "TryCreate fields differ");
        actual = (attempt ? "OK\t" : "TRY_FALSE\t") + fields(value);
    } else {
        require(!attempt, "TryCreate accepted invalid input");
        require(before == fields(value), "failure mutated destination");
        actual = status == UriStatus::ArgumentNull ? "System.ArgumentNullException" :
                 status == UriStatus::Format ? "System.UriFormatException" : "Unsupported";
    }
    if (actual != expected) {
        std::cerr << "row " << row << " expected " << expected << "\nactual " << actual << '\n';
        return false;
    }
    return true;
}

void exclusions() {
    HttpUri value;
    require(HttpUri::parse(u"https://example.test/base", value) == UriStatus::Success, "bad sentinel");
    const auto before = fields(value);
    const std::u16string too_long(65520, u'a');
    const std::u16string broken(1, static_cast<char16_t>(0xd800));
    for (const auto text : {u"ftp://example.test/", u"http://例.test/", u"http://[fe80::1%5]/",
                            too_long.c_str(), broken.c_str()}) {
        require(HttpUri::parse(text, value) == UriStatus::Unsupported, "unsupported form accepted");
        require(before == fields(value), "unsupported form changed destination");
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: compat_uri oracle.txt");
        exclusions();
        std::ifstream stream(argv[1]);
        require(stream.good(), "cannot read oracle");
        unsigned rows = 0, differences = 0;
        std::string line;
        while (std::getline(stream, line)) {
            if (!compare(line, ++rows)) {
                ++differences;
            }
        }
        require(stream.eof() && rows == 581, "incomplete oracle");
        std::cout << "NovaCLR URI component " << rows << " rows " << differences << " differences\n";
        return differences ? EXIT_FAILURE : EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
