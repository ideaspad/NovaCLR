// Exercise registration and retry through the public C ABI alone.
#include <novaclr.h>

#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<uint8_t>;
using Values = std::array<int32_t, 5>;
constexpr Values inputs{0, 1, -1, INT32_MIN, INT32_MAX};
constexpr Values untouched{-781911, -781912, -781913, -781914, -781915};

void check(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error(message);
}

Bytes read_image(const char* path) {
    std::ifstream file(path, std::ios::binary);
    check(file.good(), path);
    Bytes bytes{std::istreambuf_iterator<char>(file), {}};
    check(!bytes.empty() && bytes.size() <= UINT32_MAX && !file.bad(), path);
    return bytes;
}

struct Case {
    std::string name;
    Values expected{};
    uint64_t method = 0;
};

std::vector<Case> read_cases(const char* path) {
    std::ifstream file(path);
    std::vector<Case> result;
    std::set<std::string> names;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream row(line);
        Case item;
        std::string owner, trailing;
        row >> owner >> item.name;
        for (auto& value : item.expected) row >> value;
        check(row && owner == "ConvertNumeric" && names.insert(item.name).second && !(row >> trailing),
              "invalid oracle: " + line);
        result.push_back(item);
    }
    check(!result.empty() && file.eof() && !file.bad(), path);
    return result;
}

std::string diagnostic() {
    uint32_t size = 0;
    check(!novaclr_diagnostic(nullptr, 0, &size) && size > 1 && size <= 65536, "diagnostic size");
    std::vector<char> storage(size);
    check(!novaclr_diagnostic(storage.data(), size, &size) && size == storage.size() && !storage.back(),
          "diagnostic read");
    const std::string text(storage.data());
    check(text.size() + 1 == size && text.find_first_of("\t\r\n") == std::string::npos, "diagnostic format");
    return text;
}

class Context {
public:
    Context() {
        check(!novaclr_create(NOVACLR_ABI_V1, &id_) && id_ && id_ != UINT64_MAX, "create");
    }
    ~Context() { if (id_) novaclr_destroy(id_); }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    uint64_t add(const Bytes& bytes) {
        uint64_t image = UINT64_MAX;
        check(!novaclr_load(id_, bytes.data(), static_cast<uint32_t>(bytes.size()), &image) &&
              image && image != UINT64_MAX && images_.insert(image).second, "load or repeated image handle");
        return image;
    }

    void bind(const Bytes& app, std::vector<Case>& cases) {
        const auto image = add(app);
        std::set<uint64_t> methods;
        for (auto& item : cases) {
            item.method = UINT64_MAX;
            check(!novaclr_resolve(id_, image, "ConvertNumeric", item.name.c_str(), "i32(i32)", &item.method) &&
                  item.method && item.method != UINT64_MAX && methods.insert(item.method).second,
                  "resolve " + item.name);
        }
    }

    void invoke(const char* lane, const char* phase, const std::vector<Case>& cases) const {
        for (const auto& item : cases) {
            const auto label = std::string(lane) + "/" + phase + "/" + item.name;
            Values batch = untouched;
            const auto status = novaclr_invoke_i32_batch(id_, item.method, inputs.data(), 1,
                                                         static_cast<uint32_t>(inputs.size()), batch.data());
            const auto batch_error = status ? diagnostic() : "-";
            check(!status || (status == 5 && batch == untouched), label + " batch status or sentinel");
            // Report pre-registration successes verbatim for the old service profile.
            // All builds must match the reference after the second dependency arrives.
            if (std::string(phase) == "both")
                check(!status && batch == item.expected, label + " recovery");
            std::string error;
            for (size_t i = 0; i < inputs.size(); ++i) {
                auto actual = untouched[i];
                const auto code = novaclr_invoke_i32(id_, item.method, &inputs[i], 1, &actual);
                const auto detail = code ? diagnostic() : "-";
                check(code == status && actual == batch[i], label + " single result or sentinel");
                if (!i) error = detail;
                check(detail == error, label + " inconsistent binding diagnostics");
            }
            std::cout << lane << '\t' << phase << '\t' << item.name << '\t' << item.method << '\t'
                      << status << '\t' << error << '\t' << batch_error;
            for (auto value : batch) std::cout << '\t' << value;
            std::cout << '\n';
        }
    }

    void close() {
        check(!novaclr_destroy(id_), "destroy");
        id_ = 0;
    }

private:
    uint64_t id_ = 0;
    std::set<uint64_t> images_;
};
}  // namespace

int main(int argc, char** argv) try {
    check(argc == 6 && novaclr_abi_version() == NOVACLR_ABI_V1, "expected app oracle facade core wrong-facade");
    const auto app = read_image(argv[1]);
    auto cases = read_cases(argv[2]);
    const auto facade = read_image(argv[3]), core = read_image(argv[4]), wrong = read_image(argv[5]);
    for (bool reverse : {false, true}) {
        const auto* lane = reverse ? "core-first" : "facade-first";
        Context ctx;
        ctx.bind(app, cases);
        ctx.invoke(lane, "missing", cases);
        ctx.add(reverse ? core : facade);
        ctx.invoke(lane, reverse ? "core" : "facade", cases);
        ctx.add(reverse ? facade : core);
        ctx.invoke(lane, "both", cases);
        ctx.add(reverse ? core : facade);
        ctx.invoke(lane, reverse ? "duplicate-core" : "duplicate-facade", cases);
        ctx.close();
    }
    // A different version is neither a substitute nor an ambiguity.
    Context ctx;
    ctx.bind(app, cases);
    ctx.add(wrong);
    ctx.add(core);
    ctx.invoke("version", "wrong", cases);
    ctx.add(facade);
    ctx.invoke("version", "both", cases);
    ctx.close();
    check(std::cout.flush().good(), "report write");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
