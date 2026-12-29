// Common ABI fixture included inside each order probe's anonymous namespace.
using Bytes = std::vector<uint8_t>;
constexpr int32_t guard = 0x13579bdf;

std::string diagnostic() {
    char text[1024]{};
    uint32_t size = sizeof(text);
    return novaclr_diagnostic(text, size, &size) == 0 ? text : "<unavailable>";
}

void check(bool ok, int line, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line=%d %s diagnostic=%s\n", line, what, diagnostic().c_str());
    std::exit(1);
}
#define CHECK(x) check((x), __LINE__, #x)

Bytes read(const char* path) {
    std::ifstream input(path, std::ios::binary);
    CHECK(input.good());
    return {std::istreambuf_iterator<char>(input), {}};
}

struct Context {
    uint64_t id = 0;
    uint64_t image;

    explicit Context(const Bytes& client) {
        CHECK(novaclr_create(NOVACLR_ABI_V1, &id) == 0 && id);
        image = load(client);
    }
    ~Context() { CHECK(!novaclr_destroy(id)); }

    uint64_t load(const Bytes& bytes) const {
        uint64_t handle = 0;
        CHECK(!bytes.empty() && bytes.size() <= UINT32_MAX);
        CHECK(!novaclr_load(id, bytes.data(), static_cast<uint32_t>(bytes.size()), &handle) && handle);
        return handle;
    }
    uint64_t method(const char* name) const {
        uint64_t handle = 0;
        CHECK(!novaclr_resolve(id, image, "Entry", name, "i32(i32)", &handle) && handle);
        return handle;
    }
    void run(uint64_t handle, int32_t input, int32_t status, int32_t expected) const {
        int32_t output = guard;
        const auto actual = novaclr_invoke_i32(id, handle, &input, 1, &output);
        if (actual != status || output != (status ? guard : expected))
            std::fprintf(stderr, "input=%d status=%d output=%d\n", input, actual, output);
        CHECK(actual == status && output == (status ? guard : expected));
    }

    Plan compile(ModuleIndex& index, const char* name) const {
        const metadata::Method* target = nullptr;
        const metadata::Image* source = nullptr;
        vm::Registry* registry = nullptr;
        CHECK(!host::find_method(id, method(name), source, target));
        CHECK(!host::get_registry(id, registry));
        return index.compile(*source, *target, registry->loaded_images());
    }
};
