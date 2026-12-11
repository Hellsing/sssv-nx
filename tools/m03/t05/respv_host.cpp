// Host-side harness for the pinned re-spirv optimizer.
//
// Usage:
//   respv_host <in.spv> <out.spv> <ccL> <ccH> <omL> <omH> <flags>
//
// It parses the input with the genuine respv::Shader, runs
// respv::Optimizer::run with the five RT64 raster spec constants, and writes
// the optimized SPIR-V for independent spirv-val/spirv-dis inspection. This is
// a verification tool, not part of the Switch fixture.

#include "re-spirv.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static bool
read_file(const char *path, std::vector<uint8_t> *out)
{
    std::FILE *f = std::fopen(path, "rb");
    if (f == nullptr)
        return false;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size <= 0) {
        std::fclose(f);
        return false;
    }
    out->resize(static_cast<size_t>(size));
    const bool ok = std::fread(out->data(), 1, out->size(), f) == out->size();
    std::fclose(f);
    return ok;
}

int
main(int argc, char **argv)
{
    if (argc != 8) {
        std::fprintf(stderr,
                     "usage: %s <in.spv> <out.spv> <ccL> <ccH> <omL> <omH> "
                     "<flags>\n",
                     argv[0]);
        return 2;
    }

    std::vector<uint8_t> input;
    if (!read_file(argv[1], &input)) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }

    const uint32_t values[5] = {
        static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 0)),
        static_cast<uint32_t>(std::strtoul(argv[4], nullptr, 0)),
        static_cast<uint32_t>(std::strtoul(argv[5], nullptr, 0)),
        static_cast<uint32_t>(std::strtoul(argv[6], nullptr, 0)),
        static_cast<uint32_t>(std::strtoul(argv[7], nullptr, 0)),
    };

    respv::Shader shader;
    if (!shader.parse(input.data(), input.size()) || shader.empty()) {
        std::fprintf(stderr, "re-spirv parse failed\n");
        return 1;
    }

    respv::SpecConstant constants[5];
    for (int i = 0; i < 5; i++)
        constants[i] = respv::SpecConstant(static_cast<uint32_t>(i), {values[i]});

    std::vector<uint8_t> optimized;
    if (!respv::Optimizer::run(shader, constants, 5, optimized)) {
        std::fprintf(stderr, "re-spirv optimization failed\n");
        return 1;
    }

    std::FILE *f = std::fopen(argv[2], "wb");
    if (f == nullptr)
        return 1;
    const size_t written = std::fwrite(optimized.data(), 1, optimized.size(), f);
    std::fclose(f);
    if (written != optimized.size())
        return 1;

    std::printf("in=%zu out=%zu\n", input.size(), optimized.size());
    return 0;
}
