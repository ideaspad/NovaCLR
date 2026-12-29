#include "metadata/image.h"
#include "vm/typed/linked_encoding_utf32.h"
#include "vm/typed/plan.h"

#include <cstdio>
#include <fstream>
#include <vector>

static std::vector<uint8_t> read_file(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("usage: probe_bind_utf32 <CoreLib.dll>\n");
        return 2;
    }
    try {
        const auto bytes = read_file(argv[1]);
        if (bytes.empty()) {
            std::printf("ERR: cannot read %s\n", argv[1]);
            return 2;
        }
        const auto image = novaclr::metadata::parse_image(bytes.data(), bytes.size());
        const novaclr::vm::typed::Module core(image);
        uint32_t root = 0;
        for (const auto& m : image.methods) {
            if (m.type == "System.Text.Encoding" && m.name == "get_UTF32") {
                root = m.token;
                break;
            }
        }
        if (!root) {
            std::printf("ERR: get_UTF32 not found\n");
            return 2;
        }
        novaclr::vm::typed::LinkedEncodingUtf32 graph(core, root);
        std::printf("PROBE_BIND_UTF32_OK root=0x%08x bytes=%zu\n", root, graph.bytes());
        return 0;
    } catch (const novaclr::metadata::ParseError& e) {
        std::printf("PARSE_ERROR status=%d offset=%zu reason=%s\n", e.status, e.offset, e.reason);
        return 1;
    } catch (const novaclr::ir::Error& e) {
        std::printf("IR_ERROR status=%d token=0x%08x il=0x%x reason=%s\n", e.status, e.token, static_cast<unsigned>(e.il_offset), e.reason);
        return 1;
    } catch (const std::exception& e) {
        std::printf("STD_ERROR %s\n", e.what());
        return 1;
    }
}
