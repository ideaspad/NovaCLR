#include "vm/reflection/catalog.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>

namespace {

namespace md = novaclr::metadata;
using namespace novaclr::vm::reflection;

void check_at(bool ok, int line) {
    if (!ok) {
        throw std::runtime_error("custom attribute invariant failed at line " + std::to_string(line));
    }
}
#define check(ok) check_at((ok), __LINE__)

std::string show(const Catalog& catalog, const AttributeArgument& arg) {
    using md::ElementType;
    static const char* const names[] = {"", "", "Boolean", "Char", "SByte", "Byte", "Int16",
        "UInt16", "Int32", "UInt32", "Int64", "UInt64", "Single", "Double", "String"};
    const auto element = static_cast<unsigned>(arg.element);
    std::ostringstream s;
    if (arg.element == ElementType::Object) {
        check(arg.values.empty());
        if (!arg.array) {
            check(arg.boxed.size() == 1);
            return show(catalog, arg.boxed.front());
        }
        s << "System.Object";
    } else if (arg.element == ElementType::Class) {
        s << "System.Type";
    } else if (arg.element == ElementType::ValueType) {
        const auto& type = catalog.types().at((arg.enum_token & 0xffffff) - 2);
        check(type.token == arg.enum_token);
        s << type.full_name;
    } else {
        check(element >= 2 && element <= 14);
        s << "System." << names[element];
    }
    s << (arg.array ? "[]=" : "=") << std::uppercase << std::hex;
    if (arg.null_array) {
        check(arg.array && arg.values.empty() && arg.boxed.empty());
        return s.str() + "-";
    }
    if (arg.array) {
        s << '[';
    } else {
        check(arg.values.size() == 1);
    }
    for (size_t i = 0; i < arg.boxed.size(); ++i) {
        check(arg.element == ElementType::Object);
        s << (i ? "," : "") << show(catalog, arg.boxed[i]);
    }
    for (size_t i = 0; i < arg.values.size(); ++i) {
        if (i) {
            s << ',';
        }
        const auto& value = arg.values[i];
        if (arg.element == ElementType::Class) {
            if (value.type_token) {
                const auto& type = catalog.types().at((value.type_token & 0xffffff) - 2);
                check(type.token == value.type_token &&
                      (value.text == type.full_name || value.text == type.full_name + "[]"));
            }
            s << value.text.value_or("-");
        } else if (arg.element != ElementType::String) {
            s << value.bits;
        } else if (!value.text) {
            s << '-';
        } else {
            s << 'x';
            for (unsigned char c : *value.text) {
                constexpr char digits[] = "0123456789ABCDEF";
                s << digits[c >> 4] << digits[c & 15];
            }
        }
    }
    if (arg.array) {
        s << ']';
    }
    return s.str();
}

std::string describe(const Catalog& catalog, const AttributeData& data) {
    std::ostringstream s;
    s << data.reference.target << ':' << data.reference.constructor << ':' << data.type_name << '|';
    for (size_t i = 0; i < data.fixed.size(); ++i) {
        s << (i ? ";" : "") << show(catalog, data.fixed[i]);
    }
    s << '|';
    std::vector<std::string> lines;
    for (const auto& named : data.named) {
        lines.push_back((named.kind == Kind::Field ? "F:" : "P:") + named.name + ":" +
                        show(catalog, named.argument));
    }
    std::sort(lines.begin(), lines.end());
    for (size_t i = 0; i < lines.size(); ++i) {
        s << (i ? ";" : "") << lines[i];
    }
    return s.str();
}

void negatives(const md::Image& image, const Catalog& catalog) {
    const auto target = catalog.find_type("Tags.Tagged`1").token;
    const auto field = catalog.find(target, Kind::Field, Instance | Public, "Data").token;
    const auto method = catalog.find(target, Kind::Method, Instance | Public, "Score").token;
    check(target && field && method);
    const md::PeView pe(image.bytes);
    const md::Tables tables(pe);
    uint32_t mark = 0, obsolete = 0, array = 0, boolean = 0;
    for (auto item : catalog.attribute_rows()) {
        if (item.target == field) {
            ((item.constructor >> 24) == 6 ? mark : obsolete) = item.token;
        }
        if (item.target == target) {
            const auto value = catalog.attribute_data(item.token);
            if (value.fixed.size() == 14) {
                boolean = item.token;
            } else if (value.fixed.size() == 2 && !value.fixed[1].values[0].text) {
                array = item.token;
            }
        }
    }
    check(mark && obsolete && array && boolean);
    const auto range = [&](uint32_t token) {
        return tables.blob(tables.get(12, token & 0xffffff, 2));
    };
    const auto reject_image = [&](uint32_t token, const std::vector<uint8_t>& bytes,
                                  int status, size_t expected) {
        const auto malformed = md::parse_image(bytes.data(), bytes.size());
        const Catalog view(malformed);
        try {
            (void)view.attribute_data(token);
        } catch (const md::ParseError& error) {
            if (error.status != status || error.offset != expected) {
                std::cerr << error.reason << " at " << error.offset << ", expected " << expected << '\n';
                throw;
            }
            return;
        }
        throw std::runtime_error("corrupt attribute accepted");
    };
    const auto reject = [&](uint32_t token, size_t at, uint8_t changed, int status, size_t expected) {
        auto bytes = image.bytes;
        check(bytes.at(at) != changed);
        bytes[at] = changed;
        reject_image(token, bytes, status, expected);
    };
    const auto body = range(mark);
    check(body.size == 14 && image.bytes.at(body.offset + 6) == 5);
    reject(mark, body.offset, 0, 3, body.offset);                         // Prolog.
    reject(mark, body.offset + 6, 32, 3, body.offset + 7);                 // Payload overrun.
    reject(mark, body.offset + 6, 0xe0, 3, body.offset + 6);               // Bad compressed size.
    reject(mark, body.offset + 7, 0xc0, 3, body.offset + 7);               // Bad UTF-8.
    reject(mark, body.offset + 13, 0xff, 7, body.offset + 12);             // Named count limit.
    const auto first = range(boolean).offset + 2;
    reject(boolean, first, 2, 3, first);
    const auto named = range(array).offset + 9;
    check(image.bytes.at(named) == 0x54 && image.bytes.at(named + 8) == 0x53);
    reject(array, named - 2, 0, 3, named);                                // Trailing data.
    reject(array, named, 0, 3, named);                                    // Invalid kind.
    reject(array, named, 0x53, 3, named);                                 // Property as field.
    reject(array, named + 1, 8, 3, named);                                // Name is not Int32.
    reject(array, named + 3, 'Z', 3, named);                              // Unknown member.
    const auto mark_type = catalog.find_type("Tags.MarkAttribute").token;
    const auto setter = catalog.find(mark_type, Kind::Method, Instance | Public, "set_Name").token;
    check(setter != 0);
    const auto flags = tables.offset(6, setter & 0xffffff, 2);
    const auto private_setter = static_cast<uint8_t>((image.bytes.at(flags) & 0xf8u) | 1u);
    reject(array, flags, private_setter, 3, named);
    const auto length = named + 8 + 3 + 1 + 6;
    check(image.bytes.at(length) == 3);
    reject(array, length + 3, 1, 7, length + 4);                           // Huge array.
    const auto ctor = tables.offset(12, mark & 0xffffff, 1);
    check((method & 0xffffff) < 32 && image.bytes.at(ctor + 1) == 0);
    reject(mark, ctor, static_cast<uint8_t>((method << 3) | 2), 3, ctor);   // Not .ctor.
    const auto reference = tables.offset(12, obsolete & 0xffffff, 1);
    const auto key = tables.blob(tables.get(35, 1, 5));
    check(key.size == 8);
    reject(obsolete, key.offset, image.bytes.at(key.offset) ^ 1, 5, reference);

    const auto records = catalog.find_type("Tags.Records").token;
    uint32_t rich = 0, mixed = 0, framework = 0, simple = 0;
    for (auto item : catalog.attribute_rows()) {
        if (item.target != records) {
            continue;
        }
        const auto body_start = range(item.token).offset;
        switch (image.bytes.at(body_start + 2)) {
        case 12: rich = item.token; break;      // Type Tags.Records.
        case 0x62: framework = item.token; break; // Type System.Int32[].
        case 0x1d:
            if (image.bytes.at(body_start + 3) == 0x51) {
                mixed = item.token;             // Boxed Object[], not another boxed array.
            }
            break;
        case 0x0e: simple = item.token; break;  // Boxed null.
        default: break;
        }
    }
    check(rich && mixed && framework && simple);
    const auto type_name = range(rich).offset + 2;
    reject(rich, type_name + 1, 'Z', 5, type_name);                       // Local miss.
    reject(rich, type_name + 1, 0, 3, type_name);                         // Embedded NUL.
    const auto qualified = range(framework).offset + 2;
    reject(framework, qualified + 0x62, '0', 5, qualified);                // Wrong identity.
    const auto box = range(simple).offset + 2;
    reject(simple, box, 0x1c, 3, box);                                     // Signature tag in blob.
    reject(simple, box, 0x51, 3, box);                                     // Object as concrete value.
    reject(simple, box, 0x55, 3, box + 1);                                 // Absent enum name.
    const auto sequence = range(mixed).offset + 2;
    check(image.bytes.at(sequence + 1) == 0x51);
    reject(mixed, sequence + 1, 0x1d, 3, sequence + 1);                    // Array of arrays tag.
    reject(mixed, sequence + 4, 1, 7, sequence + 6);                       // Large boxed array.
    auto nested = image.bytes;
    size_t pos = sequence;
    for (unsigned depth = 0; depth < 9; ++depth) {
        constexpr uint8_t single[] = {0x1d, 0x51, 1, 0, 0, 0};
        for (uint8_t b : single) {
            nested.at(pos++) = b;
        }
    }
    reject_image(mixed, nested, 7, pos - 4);                               // Nested Object[].
    nested.at(sequence + 8) = 0xff;
    nested.at(sequence + 9) = 0xff;
    reject_image(mixed, nested, 7, sequence + 12);                        // Shared count budget.
    const auto code = type_name + 13 + 1 + 4 + 16 + 2 + 2;
    check(image.bytes.at(code) == 0x53 && image.bytes.at(code + 1) == 0x55);
    reject(rich, code + 3, 'Z', 5, code + 2);                              // Unknown enum.
    reject(rich, code + 11, 'a', 3, code);                                 // Code vs Coda.
    const auto rich_data = catalog.attribute_data(rich);
    const auto tiny = catalog.find_type("Tags.Tiny").token;
    check(rich_data.fixed.at(0).values.at(0).type_token == records);
    check(rich_data.fixed.at(1).enum_token == tiny &&
          rich_data.fixed.at(1).underlying == md::ElementType::I1);
    const auto storage = catalog.find(tiny, Kind::Field, Instance | Public, "value__").token;
    const auto field_sig = tables.blob(tables.get(4, storage & 0xffffff, 2));
    const auto signature = tables.blob(tables.get(6, rich_data.reference.constructor & 0xffffff, 4));
    const auto tiny_ref = signature.offset + 6;
    check(image.bytes.at(tiny_ref) == ((tiny & 0xffffff) << 2));
    reject(rich, field_sig.offset + 1, 0x0c, 3, tiny_ref);                  // Non-integral storage.
    reject(rich, tiny_ref, static_cast<uint8_t>(records << 2), 5, tiny_ref); // Not an enum.
}

}  // namespace

int main(int argc, char** argv) try {
    check(argc == 3);
    std::ifstream dll(argv[1], std::ios::binary);
    std::ifstream queries(argv[2]);
    check(dll && queries);
    std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(dll), {});
    const auto image = md::parse_image(bytes.data(), bytes.size());
    const Catalog catalog(image);
    negatives(image, catalog);
    std::string text;
    while (std::getline(queries, text)) {
        std::cout << text << '\t';
        if (text == "rows") {
            bool first = true;
            for (const auto& item : catalog.attribute_rows()) {
                std::cout << (first ? "" : ",") << item.token << ':' << item.target << ':' << item.constructor;
                first = false;
            }
        } else {
            std::istringstream input(text);
            std::string op;
            uint32_t token = 0;
            input >> op >> token;
            check(!input.fail() && input.eof());
            try {
                const auto data = catalog.attribute_data(token);
                check(op == "data" && data.reference.token == token);
                std::cout << describe(catalog, data);
            } catch (const md::ParseError& error) {
                if (op != "unsupported" || error.status != 5) {
                    throw;
                }
                std::cout << error.status;
            }
        }
        std::cout << '\n';
    }
    check(queries.eof());
    return 0;
} catch (const md::ParseError& error) {
    std::cerr << error.status << " at " << error.offset << ' ' << error.reason << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
