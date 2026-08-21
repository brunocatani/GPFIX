#include "fixes/WaterReflectionStereoPatch.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <vector>

int wmain(const int argumentCount, wchar_t** arguments)
{
    if (argumentCount != 3 || !arguments) {
        return 2;
    }
    std::ifstream input(
        std::filesystem::path(arguments[1]),
        std::ios::binary);
    if (!input) {
        return 3;
    }
    const std::vector<char> bytes{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>{}
    };
    if (!input.eof() && input.fail()) {
        return 4;
    }
    const auto stock = std::as_bytes(std::span{ bytes });
    std::vector<std::byte> patched;
    if (!gpfix::fixes::patchStockWaterReflectionStereoUv(
            stock,
            patched)) {
        return 5;
    }

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    if (FAILED(D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            0,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            device.GetAddressOf(),
            nullptr,
            context.GetAddressOf()))) {
        return 6;
    }
    Microsoft::WRL::ComPtr<ID3D11PixelShader> shader;
    if (FAILED(device->CreatePixelShader(
            patched.data(),
            patched.size(),
            nullptr,
            shader.GetAddressOf()))) {
        return 7;
    }

    std::ofstream output(
        std::filesystem::path(arguments[2]),
        std::ios::binary | std::ios::trunc);
    if (!output) {
        return 8;
    }
    output.write(
        reinterpret_cast<const char*>(patched.data()),
        static_cast<std::streamsize>(patched.size()));
    output.flush();
    return output ? 0 : 9;
}
