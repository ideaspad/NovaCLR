// ABI v1 has one owner and one active context. Destroy at a different
// suspension or completion point each round and reuse the original PE bytes.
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
constexpr Row untouched{71, 73, 79, 83, 89};

void check(bool ok, const std::string& operation) {
    if (!ok) throw std::runtime_error(operation);
}

class Session {
public:
    explicit Session(const std::vector<uint8_t>& bytes) {
        check(!novaclr_create(NOVACLR_ABI_V1, &context_), "create");
        check(!novaclr_load(context_, bytes.data(), static_cast<uint32_t>(bytes.size()), &image_), "load");
    }
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { if (context_) (void)novaclr_destroy(context_); }

    uint64_t resolve(const std::string& name) const {
        uint64_t method = 0;
        check(!novaclr_resolve(context_, image_, "Resume", name.c_str(), "i32(i32)", &method), "resolve " + name);
        return method;
    }

    void expect(const std::string& name, int32_t result) const {
        int32_t value = -1;
        check(!novaclr_invoke_i32(context_, resolve(name), inputs.data(), 1, &value) && value == result, name);
    }

    void refuse(uint64_t method, int status) const {
        Row output = untouched;
        check(novaclr_invoke_i32(context_, method, inputs.data(), 1, output.data()) == status &&
              output == untouched, "single call or sentinel");
        check(novaclr_invoke_i32_batch(context_, method, inputs.data(), 1, 5, output.data()) == status &&
              output == untouched, "batch or sentinel");
    }

    uint64_t checkpoint(unsigned phase) const {
        expect("Start", 1);
        if (phase) expect("Reject", 14);
        if (phase == 2) expect("Finish", 14578);
        const int32_t flags = phase == 0 ? 100 : phase == 1 ? 1401 : 1457815;
        expect("Poll", flags);
        uint64_t duplicate = UINT64_MAX;
        check(novaclr_create(NOVACLR_ABI_V1, &duplicate) == 8 && duplicate == UINT64_MAX, "duplicate");
        const auto publish = resolve(phase ? "Finish" : "Publish");
        bool refused = false;
        std::thread foreign([&] {
            Row output = untouched;
            refused = novaclr_invoke_i32(context_, publish, inputs.data(), 1, output.data()) == 8 &&
                output == untouched && novaclr_destroy(context_) == 8;
        });
        foreign.join();
        check(refused, "foreign owner");
        refuse(resolve("Wait"), phase == 2 ? 6 : 5);
        expect("Poll", flags);
        return publish;
    }

    void replay(const char* path) const {
        std::ifstream file(path);
        std::string type;
        int count = 0;
        while (file >> type) {
            std::string name;
            check(type == "Resume" && (file >> name), "invalid method");
            Row expected{};
            for (auto& n : expected) check(static_cast<bool>(file >> n), "invalid reference value");
            Row output = untouched;
            check(!novaclr_invoke_i32_batch(context_, resolve(name), inputs.data(), 1, 5, output.data()) &&
                  output == expected, "reference " + name);
            ++count;
        }
        check(file.eof() && count == 105, "missing reference rows");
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
        check(argc == 3 && novaclr_abi_version() == NOVACLR_ABI_V1, "expected DLL and cases");
        std::ifstream file(argv[1], std::ios::binary | std::ios::ate);
        const auto length = static_cast<std::streamoff>(file.tellg());
        check(length > 0 && length <= 64 * 1024 * 1024, "invalid image length");
        std::vector<uint8_t> bytes(static_cast<size_t>(length));
        file.seekg(0);
        check(static_cast<bool>(file.read(reinterpret_cast<char*>(bytes.data()), length)), "image read");
        for (unsigned phase = 0; phase < 3; ++phase) {
            Session old(bytes);
            const auto publish = old.checkpoint(phase);
            old.close();
            Session fresh(bytes);
            fresh.refuse(publish, 2);
            fresh.refuse(fresh.resolve("Finish"), 6);
            fresh.expect("State", 0);
            fresh.replay(argv[2]);
            fresh.close();
            std::printf("checkpoint=%u batch=525 duplicate=1 foreign=2 blocked_or_fault=2 stale=2 empty=2\n", phase);
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
