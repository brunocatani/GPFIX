#include "fixes/DirectionalShadowFix.h"

#include <cstddef>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char** argv)
{
    if (argc != 3 || !argv[1] || !argv[2]) {
        return 2;
    }

    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        return 3;
    }
    const std::vector<char> raw{
        std::istreambuf_iterator<char>{ input },
        std::istreambuf_iterator<char>{},
    };
    std::vector<std::byte> patchStorage;
    const auto selection =
        gpfix::fixes::selectDirectionalShadowPixelShader(
            raw.data(),
            raw.size(),
            patchStorage);
    if (!selection.replaced()) {
        return 4;
    }

    std::ofstream output(argv[2], std::ios::binary);
    if (!output) {
        return 5;
    }
    output.write(
        static_cast<const char*>(selection.data),
        static_cast<std::streamsize>(selection.size));
    return output ? 0 : 6;
}
