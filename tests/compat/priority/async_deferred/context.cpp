// Optional ABI v1 coverage. This executable only reads the public ABI and
// the ordered reference rows written by the independent .NET process.
#include <novaclr.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

using Row = std::array<int32_t, 5>;
constexpr Row inputs{0, 1, -1, INT32_MIN, INT32_MAX};
constexpr Row untouched{77, 78, 79, 80, 81};

void check(bool ok, const std::string& operation) {
    if (!ok) throw std::runtime_error(operation);
}

struct Case {
    std::string name;
    Row values{};
};

std::vector<Case> read_cases(const char* path) {
    std::ifstream stream(path);
    std::vector<Case> rows;
    std::string type;
    while (stream >> type) {
        Case item;
        check(type == "Deferred" && (stream >> item.name), "invalid reference method");
        for (auto& value : item.values) check(static_cast<bool>(stream >> value), "invalid reference row");
        rows.push_back(item);
    }
    check(stream.eof() && rows.size() >= 3 && rows.at(0).name == "Begin" && rows.at(2).name == "Poll",
          "missing ordered task references");
    return rows;
}

class Image {
public:
    explicit Image(const std::vector<uint8_t>& bytes) {
        check(!novaclr_create(NOVACLR_ABI_V1, &context_), "create");
        check(!novaclr_load(context_, bytes.data(), static_cast<uint32_t>(bytes.size()), &image_), "load");
    }
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    ~Image() { if (context_) (void)novaclr_destroy(context_); }

    uint64_t resolve(const std::string& method) const {
        uint64_t token = 0;
        check(!novaclr_resolve(context_, image_, "Deferred", method.c_str(), "i32(i32)", &token), method);
        return token;
    }

    void batch(const Case& item) const {
        Row values = untouched;
        check(!novaclr_invoke_i32_batch(context_, resolve(item.name), inputs.data(), 1, 5, values.data()) &&
              values == item.values, "batch " + item.name);
    }

    uint64_t probe(const std::vector<Case>& rows) const {
        batch(rows.at(0));
        const auto publish = resolve("Publish");
        bool rejected = false;
        std::thread foreign([&] {
            Row output = untouched;
            uint64_t duplicate = UINT64_MAX;
            rejected = novaclr_create(NOVACLR_ABI_V1, &duplicate) == 8 && duplicate == UINT64_MAX &&
                novaclr_invoke_i32(context_, publish, inputs.data(), 1, output.data()) == 8 && output == untouched &&
                novaclr_invoke_i32_batch(context_, publish, inputs.data(), 1, 5, output.data()) == 8 &&
                output == untouched && novaclr_destroy(context_) == 8;
        });
        foreign.join();
        check(rejected, "foreign owner or changed sentinel");
        Row pending = untouched;
        check(novaclr_invoke_i32_batch(context_, resolve("BlockTask"), inputs.data(), 1, 5, pending.data()) == 5 &&
              pending == untouched, "blocking batch or partial output");
        batch(rows.at(2));
        return publish;
    }

    void isolated(uint64_t prior) const {
        int32_t output = -77;
        check(novaclr_invoke_i32(context_, prior, inputs.data(), 1, &output) == 2 && output == -77,
              "retired completion handle");
        check(novaclr_invoke_i32(context_, resolve("Publish"), inputs.data(), 1, &output) == 6 && output == -77,
              "replacement context inherited an earlier source");
        check(!novaclr_invoke_i32(context_, resolve("Collect"), inputs.data(), 1, &output) && output == 0,
              "callback or state leaked to a replacement context");
    }

    void close() {
        check(!novaclr_destroy(context_), "destroy");
        context_ = 0;
    }

private:
    uint64_t context_ = 0;
    uint64_t image_ = 0;
};

}  // namespace

int main(int argc, char** argv) {
    try {
        check(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1, "expected image and cases");
        std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(file.tellg());
        check(length > 0 && length <= 64 * 1024 * 1024, "invalid image length");
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        file.seekg(0);
        check(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), length)), "image read");
        const auto rows = read_cases(argv[2]);
        for (int i = 0; i < 3; ++i) {
            Image prior(bytes);
            const auto handle = prior.probe(rows);
            prior.close();  // Two subscriptions remain pending.
            Image fresh(bytes);
            fresh.isolated(handle);
            for (const auto& item : rows) fresh.batch(item);
            fresh.close();
            std::printf("round=%d batch=%zu foreign=4 pending=1 retired=1 isolated=1\n", i + 1, rows.size() * 5);
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
