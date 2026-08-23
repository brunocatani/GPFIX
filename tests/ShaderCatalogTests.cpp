#include "diagnostics/FocusShadowCapture.h"
#include "diagnostics/ShaderCatalog.h"
#include "fixes/DxbcChecksum.h"
#include "fixes/ReflectionCompositeFix.h"
#include "fixes/ReflectionCompositePatch.h"
#include "fixes/SaoFix.h"
#include "fixes/SslrFix.h"
#include "fixes/SslrRaytracePatch.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <stdexcept>
#include <vector>

using gpfix::diagnostics::ShaderCatalog;
using gpfix::diagnostics::ShaderSemantic;
using gpfix::diagnostics::ShaderStage;
using gpfix::diagnostics::identifyShader;
using gpfix::diagnostics::isStockFocusShadowPixel;
using gpfix::fixes::isStockReflectionCompositePixel;
using gpfix::fixes::isStockSaoBlurH;
using gpfix::fixes::isStockSaoRawAo;
using gpfix::fixes::isStockSslrBlurHVertex;
using gpfix::fixes::isStockSslrPrepassPixel;
using gpfix::fixes::isStockSslrRaytracePixel;

namespace
{
    void require(bool condition)
    {
        if (!condition) {
            throw std::runtime_error("ShaderCatalog regression failed");
        }
    }

    void testIdentityIsStableAndIncludesDxbcChecksum()
    {
        std::array<std::byte, 32> bytecode{};
        bytecode[0] = std::byte{ 'D' };
        bytecode[1] = std::byte{ 'X' };
        bytecode[2] = std::byte{ 'B' };
        bytecode[3] = std::byte{ 'C' };
        for (std::size_t index = 4; index < bytecode.size(); ++index) {
            bytecode[index] = static_cast<std::byte>(index);
        }
        const auto first = identifyShader(bytecode.data(), bytecode.size());
        const auto second = identifyShader(bytecode.data(), bytecode.size());
        require(first.hash != 0);
        require(first.hash == second.hash);
        require(first.bytecodeSize == bytecode.size());
        require(first.hasDxbcHeader);
        require(first.dxbcChecksum[0] == 0x07060504u);

        bytecode.back() = std::byte{ 0xFF };
        const auto changed = identifyShader(bytecode.data(), bytecode.size());
        require(changed.hash != first.hash);
        require(changed.dxbcChecksum == first.dxbcChecksum);
    }

    void testCatalogRegistrationLookupAndPointerReuse()
    {
        auto catalog = std::make_unique<ShaderCatalog>();
        const std::array<std::byte, 8> pixelCode{
            std::byte{ 1 }, std::byte{ 2 }, std::byte{ 3 }, std::byte{ 4 },
            std::byte{ 5 }, std::byte{ 6 }, std::byte{ 7 }, std::byte{ 8 }
        };
        auto* pointer = reinterpret_cast<void*>(0x1000);
        auto* pixel = catalog->registerShader(
            pointer,
            ShaderStage::pixel,
            pixelCode.data(),
            pixelCode.size());
        require(pixel != nullptr);
        require(catalog->find(pointer) == pixel);
        require(pixel->stage == ShaderStage::pixel);
        require(pixel->semantic.load() == ShaderSemantic::unknown);
        require(pixel->semanticProbeState.load() == 0);

        auto computeCode = pixelCode;
        computeCode[0] = std::byte{ 9 };
        auto* compute = catalog->registerShader(
            pointer,
            ShaderStage::compute,
            computeCode.data(),
            computeCode.size());
        require(compute != nullptr);
        require(compute != pixel);
        require(catalog->find(pointer) == compute);
        require(compute->stage == ShaderStage::compute);
        require(catalog->publishedCount() == 2);
    }

    void testCatalogFailsClosedAtFixedCapacity()
    {
        auto catalog = std::make_unique<ShaderCatalog>();
        const std::array<std::byte, 1> code{ std::byte{ 1 } };
        for (std::size_t index = 0; index < ShaderCatalog::kMaxShaders;
             ++index) {
            const auto address = static_cast<std::uintptr_t>(0x1000 + index * 16);
            require(catalog->registerShader(
                reinterpret_cast<void*>(address),
                ShaderStage::pixel,
                code.data(),
                code.size()) != nullptr);
        }
        require(!catalog->registerShader(
            reinterpret_cast<void*>(0x1000000),
            ShaderStage::pixel,
            code.data(),
            code.size()));
        require(catalog->publishedCount() == ShaderCatalog::kMaxShaders);
        require(catalog->droppedCount() == 1);
    }

    template <class Predicate>
    void requireCompleteIdentity(
        const gpfix::diagnostics::ShaderIdentity& identity,
        Predicate predicate)
    {
        require(predicate(identity));

        auto changed = identity;
        ++changed.bytecodeSize;
        require(!predicate(changed));
        changed = identity;
        changed.hash ^= 1;
        require(!predicate(changed));
        for (std::size_t index = 0; index < identity.dxbcChecksum.size();
             ++index) {
            changed = identity;
            changed.dxbcChecksum[index] ^= 1;
            require(!predicate(changed));
        }
        changed = identity;
        changed.hasDxbcHeader = false;
        require(!predicate(changed));
    }

    void testSaoBlurReplacementRequiresTheCompleteStockIdentity()
    {
        gpfix::diagnostics::ShaderIdentity identity{
            .hash = 0x5186B7FAB41E51CEull,
            .bytecodeSize = 2324,
            .dxbcChecksum = {
                0x41398F0Au,
                0x77BA0310u,
                0xAF299CBCu,
                0xE9D4C63Cu,
            },
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockSaoBlurH);
    }

    void testSaoRawAoReplacementRequiresTheCompleteStockIdentity()
    {
        gpfix::diagnostics::ShaderIdentity identity{
            .hash = 0x4A8B8CB64AC24499ull,
            .bytecodeSize = 3892,
            .dxbcChecksum = {
                0xE73D9A26u,
                0x0C9AFE98u,
                0xF628F975u,
                0x0E5F8AEFu,
            },
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockSaoRawAo);
    }

    void testSslrBlurVertexReplacementRequiresTheCompleteStockIdentity()
    {
        gpfix::diagnostics::ShaderIdentity identity{
            .hash = 0x45D4CB8E6B37F5E7ull,
            .bytecodeSize = 800,
            .dxbcChecksum = {
                0xA6CDD478u,
                0xADC1E0F8u,
                0xF45AC193u,
                0xC6BAEB00u,
            },
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockSslrBlurHVertex);
    }

    void testSslrPrepassReplacementRequiresTheCompleteStockIdentity()
    {
        gpfix::diagnostics::ShaderIdentity identity{
            .hash = 0xBB9FDCC3817DC31Cull,
            .bytecodeSize = 3080,
            .dxbcChecksum = {
                0xACB92B5Fu,
                0xCC72D1AFu,
                0x2E08AF26u,
                0x715E3A04u,
            },
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockSslrPrepassPixel);
    }

    void testSslrRaytraceReplacementRequiresTheCompleteStockIdentity()
    {
        gpfix::diagnostics::ShaderIdentity identity{
            .hash = 0xE4DB1ED97A719E55ull,
            .bytecodeSize = 68624,
            .dxbcChecksum = {
                0x6DF2B232u,
                0x8530B38Cu,
                0x3A519509u,
                0xAEEE0713u,
            },
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockSslrRaytracePixel);
    }

    void testReflectionCompositeFamilyRequiresCompleteStockIdentities()
    {
        for (const auto& stock :
             gpfix::fixes::kStockReflectionCompositeIdentities) {
            gpfix::diagnostics::ShaderIdentity identity{
                .hash = stock.hash,
                .bytecodeSize = stock.bytecodeSize,
                .dxbcChecksum = stock.checksum,
                .hasDxbcHeader = true,
            };
            requireCompleteIdentity(
                identity,
                isStockReflectionCompositePixel);
        }

        auto crossedIdentity = gpfix::diagnostics::ShaderIdentity{
            .hash =
                gpfix::fixes::kStockReflectionCompositeIdentities[0].hash,
            .bytecodeSize =
                gpfix::fixes::kStockReflectionCompositeIdentities[1]
                    .bytecodeSize,
            .dxbcChecksum =
                gpfix::fixes::kStockReflectionCompositeIdentities[0]
                    .checksum,
            .hasDxbcHeader = true,
        };
        require(!isStockReflectionCompositePixel(crossedIdentity));
    }

    void testFocusShadowCaptureRequiresTheCompleteStockIdentity()
    {
        const auto& stock = gpfix::diagnostics::kStockFocusShadowIdentity;
        const auto identity = gpfix::diagnostics::ShaderIdentity{
            .hash = stock.hash,
            .bytecodeSize = stock.bytecodeSize,
            .dxbcChecksum = stock.checksum,
            .hasDxbcHeader = true,
        };
        requireCompleteIdentity(identity, isStockFocusShadowPixel);
    }

    void writeU32(
        std::vector<std::byte>& bytes,
        std::size_t offset,
        std::uint32_t value)
    {
        require(offset <= bytes.size());
        require(sizeof(value) <= bytes.size() - offset);
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    }

    [[nodiscard]] std::uint32_t readU32(
        std::span<const std::byte> bytes,
        std::size_t offset)
    {
        require(offset <= bytes.size());
        require(sizeof(std::uint32_t) <= bytes.size() - offset);
        std::uint32_t value{};
        std::memcpy(&value, bytes.data() + offset, sizeof(value));
        return value;
    }

    template <std::size_t Size>
    void appendWords(
        std::vector<std::uint32_t>& destination,
        const std::array<std::uint32_t, Size>& source)
    {
        destination.insert(destination.end(), source.begin(), source.end());
    }

    [[nodiscard]] std::vector<std::byte> makeRaytracePatchFixture()
    {
        constexpr std::array<std::uint32_t, 46> stockFade{
            0x0A000000u, 0x001000C2u, 0x00000000u, 0x00100406u,
            0x00000006u, 0x00004002u, 0x00000000u, 0x00000000u,
            0xBF000000u, 0xBF000000u,
            0x0700000Fu, 0x00100042u, 0x00000000u, 0x00100AE6u,
            0x00000000u, 0x00100AE6u, 0x00000000u,
            0x0500004Bu, 0x00100042u, 0x00000000u, 0x0010002Au,
            0x00000000u,
            0x07000000u, 0x00100042u, 0x00000000u, 0x0010002Au,
            0x00000000u, 0x0010002Au, 0x00000000u,
            0x07000033u, 0x00100042u, 0x00000000u, 0x0010002Au,
            0x00000000u, 0x00004001u, 0x3F800000u,
            0x0A000032u, 0x00100042u, 0x00000000u, 0x8010002Au,
            0x00000041u, 0x00000000u, 0x0010002Au, 0x00000000u,
            0x00004001u, 0x3F800000u,
        };
        constexpr std::array<std::uint32_t, 41> stockBounds{
            0x0A00001Du, 0x00100062u, 0x00000000u, 0x00004002u,
            0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
            0x00100106u, 0x00000006u,
            0x0A00001Du, 0x00100032u, 0x00000001u, 0x00100046u,
            0x00000006u, 0x00004002u, 0x3F800000u, 0x3F800000u,
            0x00000000u, 0x00000000u,
            0x0700003Cu, 0x00100022u, 0x00000000u, 0x0010001Au,
            0x00000000u, 0x0010000Au, 0x00000001u,
            0x0700003Cu, 0x00100022u, 0x00000000u, 0x0010002Au,
            0x00000000u, 0x0010001Au, 0x00000000u,
            0x0700003Cu, 0x00100022u, 0x00000000u, 0x0010001Au,
            0x00000001u, 0x0010001Au, 0x00000000u,
        };

        std::vector<std::uint32_t> shaderWords{
            0x00000050u,
            0,
        };
        appendWords(shaderWords, stockFade);
        shaderWords.push_back(0x0100003Eu);
        appendWords(shaderWords, stockBounds);
        shaderWords.push_back(0x0100003Eu);
        shaderWords[1] = static_cast<std::uint32_t>(shaderWords.size());

        constexpr std::size_t chunkCount = 2;
        constexpr std::size_t headerSize = 32 + chunkCount * 4;
        const auto shaderSize = shaderWords.size() * sizeof(std::uint32_t);
        const auto shaderOffset = headerSize;
        const auto statOffset = shaderOffset + 8 + shaderSize;
        const auto totalSize = statOffset + 12;
        std::vector<std::byte> fixture(totalSize);
        fixture[0] = std::byte{ 'D' };
        fixture[1] = std::byte{ 'X' };
        fixture[2] = std::byte{ 'B' };
        fixture[3] = std::byte{ 'C' };
        writeU32(fixture, 20, 1);
        writeU32(fixture, 24, static_cast<std::uint32_t>(totalSize));
        writeU32(fixture, 28, chunkCount);
        writeU32(fixture, 32, static_cast<std::uint32_t>(shaderOffset));
        writeU32(fixture, 36, static_cast<std::uint32_t>(statOffset));
        writeU32(fixture, shaderOffset, 0x58454853u);
        writeU32(
            fixture,
            shaderOffset + 4,
            static_cast<std::uint32_t>(shaderSize));
        std::memcpy(
            fixture.data() + shaderOffset + 8,
            shaderWords.data(),
            shaderSize);
        writeU32(fixture, statOffset, 0x54415453u);
        writeU32(fixture, statOffset + 4, 4);
        writeU32(fixture, statOffset + 8, 0x12345678u);
        require(gpfix::fixes::recomputeDxbcChecksum(fixture));
        return fixture;
    }

    void testSslrRaytracePatchRebuildsAndChecksumsTheContainer()
    {
        const auto fixture = makeRaytracePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockSslrRaytracePixel(
            fixture,
            patched));
        require(patched.size() == fixture.size() + 128);
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) == oldShaderSize + 128);
        require(readU32(patched, 36) == oldStatOffset + 128);
        require(readU32(patched, oldStatOffset + 128) == 0x54415453u);
        require(readU32(patched, oldStatOffset + 136) == 0x12345678u);

        const auto originalChecksum = std::array<std::byte, 16>{
            patched[4], patched[5], patched[6], patched[7],
            patched[8], patched[9], patched[10], patched[11],
            patched[12], patched[13], patched[14], patched[15],
            patched[16], patched[17], patched[18], patched[19],
        };
        auto checksumCopy = patched;
        require(gpfix::fixes::recomputeDxbcChecksum(checksumCopy));
        require(std::equal(
            originalChecksum.begin(),
            originalChecksum.end(),
            checksumCopy.begin() + 4));

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockSslrRaytracePixel(
            patched,
            rejected));
        require(rejected.empty());

        auto corrupted = fixture;
        corrupted[56] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockSslrRaytracePixel(
            corrupted,
            rejected));
        require(rejected.empty());
    }

    [[nodiscard]] std::vector<std::byte>
        makeReflectionCompositePatchFixture()
    {
        constexpr std::array<std::uint32_t, 4> stockCameraDeclaration{
            0x04000859u,
            0x00208E46u,
            0x0000000Cu,
            0x00000033u,
        };
        constexpr std::array<std::uint32_t, 7> stockEyeMatrixOffset{
            0x07000029u,
            0x00100082u,
            0x00000001u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
            0x00000002u,
        };
        constexpr std::array<std::uint32_t, 32> stockCompressedMatrices{
            0x08000036u, 0x001000F2u, 0x00000005u, 0x06208E46u,
            0x0000000Cu, 0x00000028u, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000006u, 0x06208E46u,
            0x0000000Cu, 0x00000029u, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000007u, 0x06208E46u,
            0x0000000Cu, 0x0000002Au, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000008u, 0x06208E46u,
            0x0000000Cu, 0x0000002Bu, 0x0010003Au, 0x00000001u,
        };
        constexpr std::array<std::uint32_t, 5> stockEyeLocalIndex{
            0x05000036u,
            0x00100042u,
            0x00000000u,
            0x0010100Au,
            0x00000001u,
        };
        constexpr std::array<std::uint32_t, 13> stockCubemapSample{
            0x8D000048u,
            0x80000282u,
            0x00155543u,
            0x00100072u,
            0x00000004u,
            0x00100E46u,
            0x00000005u,
            0x00107E46u,
            0x00000008u,
            0x00106000u,
            0x00000008u,
            0x0010002Au,
            0x00000000u,
        };
        constexpr std::array<std::uint32_t, 7> stockPositionReconstruction{
            0x0700000Eu,
            0x00100072u,
            0x00000004u,
            0x00100246u,
            0x00000005u,
            0x00100AA6u,
            0x00000000u,
        };
        constexpr std::array<std::uint32_t, 7> stockReflectionDot{
            0x07000010u,
            0x00100042u,
            0x00000000u,
            0x00100346u,
            0x00000004u,
            0x00100246u,
            0x0000000Au,
        };
        constexpr std::array<std::uint32_t, 35> stockSslrAlphaBlend{
            0x08000038u, 0x00100042u, 0x00000000u, 0x0010003Au,
            0x00000005u, 0x0020802Au, 0x00000000u, 0x00000002u,
            0x07000033u, 0x00100042u, 0x00000000u, 0x0010002Au,
            0x00000000u, 0x00004001u, 0x3F800000u,
            0x0B000032u, 0x00100072u, 0x00000005u, 0x00100246u,
            0x00000005u, 0x00208006u, 0x00000000u, 0x00000001u,
            0x80100246u, 0x00000041u, 0x00000004u,
            0x09000032u, 0x00100072u, 0x00000004u, 0x00100AA6u,
            0x00000000u, 0x00100246u, 0x00000005u, 0x00100246u,
            0x00000004u,
        };
        constexpr std::array<std::uint32_t, 7> stockFinalCompositeOutput{
            0x07000038u,
            0x00102072u,
            0x00000000u,
            0x00100006u,
            0x00000000u,
            0x00100246u,
            0x00000001u,
        };
        std::vector<std::uint32_t> shaderWords{
            0x00000050u,
            0,
        };
        appendWords(shaderWords, stockCameraDeclaration);
        appendWords(shaderWords, stockEyeMatrixOffset);
        appendWords(shaderWords, stockCompressedMatrices);
        appendWords(shaderWords, stockEyeLocalIndex);
        appendWords(shaderWords, stockPositionReconstruction);
        appendWords(shaderWords, stockReflectionDot);
        appendWords(shaderWords, stockCubemapSample);
        appendWords(shaderWords, stockSslrAlphaBlend);
        appendWords(shaderWords, stockFinalCompositeOutput);
        shaderWords.push_back(0x0100003Eu);
        shaderWords[1] = static_cast<std::uint32_t>(shaderWords.size());

        constexpr std::size_t chunkCount = 2;
        constexpr std::size_t headerSize = 32 + chunkCount * 4;
        const auto shaderSize = shaderWords.size() * sizeof(std::uint32_t);
        const auto shaderOffset = headerSize;
        const auto statOffset = shaderOffset + 8 + shaderSize;
        const auto totalSize = statOffset + 12;
        std::vector<std::byte> fixture(totalSize);
        fixture[0] = std::byte{ 'D' };
        fixture[1] = std::byte{ 'X' };
        fixture[2] = std::byte{ 'B' };
        fixture[3] = std::byte{ 'C' };
        writeU32(fixture, 20, 1);
        writeU32(fixture, 24, static_cast<std::uint32_t>(totalSize));
        writeU32(fixture, 28, chunkCount);
        writeU32(fixture, 32, static_cast<std::uint32_t>(shaderOffset));
        writeU32(fixture, 36, static_cast<std::uint32_t>(statOffset));
        writeU32(fixture, shaderOffset, 0x58454853u);
        writeU32(
            fixture,
            shaderOffset + 4,
            static_cast<std::uint32_t>(shaderSize));
        std::memcpy(
            fixture.data() + shaderOffset + 8,
            shaderWords.data(),
            shaderSize);
        writeU32(fixture, statOffset, 0x54415453u);
        writeU32(fixture, statOffset + 4, 4);
        writeU32(fixture, statOffset + 8, 0x87654321u);
        require(gpfix::fixes::recomputeDxbcChecksum(fixture));
        return fixture;
    }

    void testReflectionCompositePatchReloadsRegularSurfaceMatrices()
    {
        const auto fixture = makeReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            fixture,
            patched));
        require(patched.size() == fixture.size() + 632);
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) == oldShaderSize + 632);
        require(readU32(patched, 36) == oldStatOffset + 632);
        require(readU32(patched, oldStatOffset + 632) == 0x54415453u);
        require(readU32(patched, oldStatOffset + 640) == 0x87654321u);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        require(readU32(patched, cameraDeclarationOffset) == 0x04000859u);
        require(readU32(patched, cameraDeclarationOffset + 12) == 61);
        constexpr std::size_t eyeMatrixOffset =
            cameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        require(readU32(patched, eyeMatrixOffset) == 0x07000029u);
        constexpr std::size_t compressedMatrixOffset =
            eyeMatrixOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, compressedMatrixOffset + 20) == 32);
        require(readU32(patched, compressedMatrixOffset + 52) == 33);
        require(readU32(patched, compressedMatrixOffset + 84) == 34);
        require(readU32(patched, compressedMatrixOffset + 116) == 35);
        constexpr std::size_t eyeLocalOffset =
            eyeMatrixOffset + 39 * sizeof(std::uint32_t);
        require(readU32(patched, eyeLocalOffset) == 0x05000036u);
        constexpr std::size_t surfaceSetupOffset =
            eyeLocalOffset + 5 * sizeof(std::uint32_t);
        require(readU32(patched, surfaceSetupOffset) == 0x07000038u);
        require(readU32(patched, surfaceSetupOffset + 28) == 0x0500001Au);
        require(readU32(patched, surfaceSetupOffset + 48) == 0x09000032u);
        require(readU32(patched, surfaceSetupOffset + 84) == 0x0700001Du);
        require(readU32(patched, surfaceSetupOffset + 112) == 0x07000001u);
        require(readU32(patched, surfaceSetupOffset + 140) == 0x08000036u);
        require(readU32(patched, surfaceSetupOffset + 160) == 32);
        require(readU32(patched, surfaceSetupOffset + 192) == 33);
        require(readU32(patched, surfaceSetupOffset + 224) == 34);
        require(readU32(patched, surfaceSetupOffset + 256) == 35);
        require(readU32(patched, surfaceSetupOffset + 268) == 0x07000011u);
        constexpr std::size_t reconstructionOffset =
            surfaceSetupOffset + 95 * sizeof(std::uint32_t);
        require(readU32(patched, reconstructionOffset) == 0x0700000Eu);
        constexpr std::size_t surfaceAnchorOffset =
            reconstructionOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, surfaceAnchorOffset) == 0x0700001Du);
        require(readU32(patched, surfaceAnchorOffset + 28) == 0x07000001u);
        require(readU32(patched, surfaceAnchorOffset + 56) == 0x0A000000u);
        require(readU32(patched, surfaceAnchorOffset + 76) == 59);
        require(readU32(patched, surfaceAnchorOffset + 92) == 60);
        constexpr std::size_t reflectionDotOffset =
            surfaceAnchorOffset + 63 * sizeof(std::uint32_t);
        require(readU32(patched, reflectionDotOffset) == 0x07000010u);
        require(readU32(patched, reflectionDotOffset + 24) == 10);
        constexpr std::size_t cubemapSampleOffset =
            reflectionDotOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        require(readU32(patched, cubemapSampleOffset + 12) == 0x00100072u);
        require(readU32(patched, cubemapSampleOffset + 16) == 4);
        constexpr std::size_t blendOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, blendOffset) == 0x08000038u);
        require(readU32(patched, blendOffset + 32) == 0x07000033u);
        require(readU32(patched, blendOffset + 60) == 0x0B000032u);
        require(readU32(patched, blendOffset + 104) == 0x09000032u);
        constexpr std::size_t outputOffset =
            blendOffset + 35 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x07000038u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 8) == 0);
        require(readU32(patched, outputOffset + 12) == 0x00100006u);
        require(readU32(patched, outputOffset + 16) == 0);
        require(readU32(patched, outputOffset + 20) == 0x00100246u);
        require(readU32(patched, outputOffset + 24) == 1);

        const auto originalChecksum = std::array<std::byte, 16>{
            patched[4], patched[5], patched[6], patched[7],
            patched[8], patched[9], patched[10], patched[11],
            patched[12], patched[13], patched[14], patched[15],
            patched[16], patched[17], patched[18], patched[19],
        };
        auto checksumCopy = patched;
        require(gpfix::fixes::recomputeDxbcChecksum(checksumCopy));
        require(std::equal(
            originalChecksum.begin(),
            originalChecksum.end(),
            checksumCopy.begin() + 4));

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            patched,
            rejected));
        require(rejected.empty());
        auto corrupted = fixture;
        constexpr std::size_t stockCameraDeclarationOffset = 48 + 8;
        corrupted[stockCameraDeclarationOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockEyeMatrixOffset =
            stockCameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        corrupted[stockEyeMatrixOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockCompressedMatrixOffset =
            stockEyeMatrixOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockCompressedMatrixOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockEyeLocalOffset =
            stockEyeMatrixOffset + 39 * sizeof(std::uint32_t);
        corrupted[stockEyeLocalOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockReconstructionOffset =
            stockEyeLocalOffset + 5 * sizeof(std::uint32_t);
        corrupted[stockReconstructionOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockReflectionDotOffset =
            stockReconstructionOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockReflectionDotOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockCubemapSampleOffset =
            stockReflectionDotOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockCubemapSampleOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockBlendOffset =
            stockCubemapSampleOffset + 13 * sizeof(std::uint32_t);
        corrupted[stockBlendOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockOutputOffset =
            stockBlendOffset + 35 * sizeof(std::uint32_t);
        corrupted[stockOutputOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
    }

    [[nodiscard]] std::vector<std::byte>
        makeConditionalReflectionCompositePatchFixture()
    {
        constexpr std::array<std::uint32_t, 4> stockCameraDeclaration{
            0x04000859u,
            0x00208E46u,
            0x0000000Cu,
            0x0000004Du,
        };
        constexpr std::array<std::uint32_t, 7> stockEyeMatrixOffset{
            0x07000029u,
            0x00100082u,
            0x00000001u,
            0x0010100Au,
            0x00000001u,
            0x00004001u,
            0x00000002u,
        };
        constexpr std::array<std::uint32_t, 32> stockCompressedMatrices{
            0x08000036u, 0x001000F2u, 0x00000004u, 0x06208E46u,
            0x0000000Cu, 0x00000028u, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000005u, 0x06208E46u,
            0x0000000Cu, 0x00000029u, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000006u, 0x06208E46u,
            0x0000000Cu, 0x0000002Au, 0x0010003Au, 0x00000001u,
            0x08000036u, 0x001000F2u, 0x00000007u, 0x06208E46u,
            0x0000000Cu, 0x0000002Bu, 0x0010003Au, 0x00000001u,
        };
        constexpr std::array<std::uint32_t, 5> stockEyeLocalIndex{
            0x05000036u,
            0x00100042u,
            0x00000000u,
            0x0010100Au,
            0x00000001u,
        };
        constexpr std::array<std::uint32_t, 13> conditionalCubemapSample{
            0x8D000048u,
            0x80000282u,
            0x00155543u,
            0x001000D2u,
            0x00000005u,
            0x00100E46u,
            0x00000007u,
            0x001079C6u,
            0x00000008u,
            0x00106000u,
            0x00000008u,
            0x0010003Au,
            0x00000000u,
        };
        constexpr std::array<std::uint32_t, 7> stockPositionReconstruction{
            0x0700000Eu,
            0x00100072u,
            0x00000003u,
            0x00100246u,
            0x00000004u,
            0x00100FF6u,
            0x00000000u,
        };
        constexpr std::array<std::uint32_t, 7> stockReflectionDot{
            0x07000010u,
            0x00100082u,
            0x00000000u,
            0x00100246u,
            0x00000006u,
            0x00100246u,
            0x00000007u,
        };
        constexpr std::array<std::uint32_t, 11> conditionalSslrSample{
            0x8B000045u,
            0x800000C2u,
            0x00155543u,
            0x001000F2u,
            0x00000006u,
            0x00100046u,
            0x00000000u,
            0x00107E46u,
            0x0000000Eu,
            0x00106000u,
            0x0000000Eu,
        };
        constexpr std::array<std::uint32_t, 9> stockConditionalFinalOutput{
            0x09000032u,
            0x00102072u,
            0x00000000u,
            0x00100006u,
            0x00000000u,
            0x00100796u,
            0x00000000u,
            0x00100246u,
            0x00000002u,
        };
        std::vector<std::uint32_t> shaderWords{
            0x00000050u,
            0,
        };
        appendWords(shaderWords, stockCameraDeclaration);
        appendWords(shaderWords, stockEyeMatrixOffset);
        appendWords(shaderWords, stockCompressedMatrices);
        appendWords(shaderWords, stockEyeLocalIndex);
        appendWords(shaderWords, stockPositionReconstruction);
        appendWords(shaderWords, stockReflectionDot);
        appendWords(shaderWords, conditionalCubemapSample);
        appendWords(shaderWords, conditionalSslrSample);
        appendWords(shaderWords, stockConditionalFinalOutput);
        shaderWords.push_back(0x0100003Eu);
        shaderWords[1] = static_cast<std::uint32_t>(shaderWords.size());

        constexpr std::size_t chunkCount = 2;
        constexpr std::size_t headerSize = 32 + chunkCount * 4;
        const auto shaderSize = shaderWords.size() * sizeof(std::uint32_t);
        const auto shaderOffset = headerSize;
        const auto statOffset = shaderOffset + 8 + shaderSize;
        const auto totalSize = statOffset + 12;
        std::vector<std::byte> fixture(totalSize);
        fixture[0] = std::byte{ 'D' };
        fixture[1] = std::byte{ 'X' };
        fixture[2] = std::byte{ 'B' };
        fixture[3] = std::byte{ 'C' };
        writeU32(fixture, 20, 1);
        writeU32(fixture, 24, static_cast<std::uint32_t>(totalSize));
        writeU32(fixture, 28, chunkCount);
        writeU32(fixture, 32, static_cast<std::uint32_t>(shaderOffset));
        writeU32(fixture, 36, static_cast<std::uint32_t>(statOffset));
        writeU32(fixture, shaderOffset, 0x58454853u);
        writeU32(
            fixture,
            shaderOffset + 4,
            static_cast<std::uint32_t>(shaderSize));
        std::memcpy(
            fixture.data() + shaderOffset + 8,
            shaderWords.data(),
            shaderSize);
        writeU32(fixture, statOffset, 0x54415453u);
        writeU32(fixture, statOffset + 4, 4);
        writeU32(fixture, statOffset + 8, 0x13572468u);
        require(gpfix::fixes::recomputeDxbcChecksum(fixture));
        return fixture;
    }

    void testReflectionCompositePatchReloadsConditionalSurfaceMatrices()
    {
        const auto fixture = makeConditionalReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            fixture,
            patched));
        require(patched.size() == fixture.size() + 632);
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) == oldShaderSize + 632);
        require(readU32(patched, 36) == oldStatOffset + 632);
        require(readU32(patched, oldStatOffset + 632) == 0x54415453u);
        require(readU32(patched, oldStatOffset + 640) == 0x13572468u);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        require(readU32(patched, cameraDeclarationOffset) == 0x04000859u);
        require(readU32(patched, cameraDeclarationOffset + 12) == 77);
        constexpr std::size_t eyeMatrixOffset =
            cameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        require(readU32(patched, eyeMatrixOffset) == 0x07000029u);
        constexpr std::size_t compressedMatrixOffset =
            eyeMatrixOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, compressedMatrixOffset + 20) == 32);
        require(readU32(patched, compressedMatrixOffset + 52) == 33);
        require(readU32(patched, compressedMatrixOffset + 84) == 34);
        require(readU32(patched, compressedMatrixOffset + 116) == 35);
        constexpr std::size_t eyeLocalOffset =
            eyeMatrixOffset + 39 * sizeof(std::uint32_t);
        require(readU32(patched, eyeLocalOffset) == 0x05000036u);
        constexpr std::size_t surfaceSetupOffset =
            eyeLocalOffset + 5 * sizeof(std::uint32_t);
        require(readU32(patched, surfaceSetupOffset) == 0x07000038u);
        require(readU32(patched, surfaceSetupOffset + 28) == 0x0500001Au);
        require(readU32(patched, surfaceSetupOffset + 48) == 0x09000032u);
        require(readU32(patched, surfaceSetupOffset + 84) == 0x0700001Du);
        require(readU32(patched, surfaceSetupOffset + 112) == 0x07000001u);
        require(readU32(patched, surfaceSetupOffset + 140) == 0x08000036u);
        require(readU32(patched, surfaceSetupOffset + 160) == 32);
        require(readU32(patched, surfaceSetupOffset + 192) == 33);
        require(readU32(patched, surfaceSetupOffset + 224) == 34);
        require(readU32(patched, surfaceSetupOffset + 256) == 35);
        require(readU32(patched, surfaceSetupOffset + 268) == 0x07000011u);
        constexpr std::size_t reconstructionOffset =
            surfaceSetupOffset + 95 * sizeof(std::uint32_t);
        require(readU32(patched, reconstructionOffset) == 0x0700000Eu);
        constexpr std::size_t surfaceAnchorOffset =
            reconstructionOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, surfaceAnchorOffset) == 0x0700001Du);
        require(readU32(patched, surfaceAnchorOffset + 28) == 0x07000001u);
        require(readU32(patched, surfaceAnchorOffset + 56) == 0x0A000000u);
        require(readU32(patched, surfaceAnchorOffset + 76) == 59);
        require(readU32(patched, surfaceAnchorOffset + 92) == 60);
        constexpr std::size_t reflectionDotOffset =
            surfaceAnchorOffset + 63 * sizeof(std::uint32_t);
        require(readU32(patched, reflectionDotOffset) == 0x07000010u);
        require(readU32(patched, reflectionDotOffset + 24) == 7);
        constexpr std::size_t cubemapSampleOffset =
            reflectionDotOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        require(readU32(patched, cubemapSampleOffset + 12) == 0x001000D2u);
        require(readU32(patched, cubemapSampleOffset + 16) == 5);
        constexpr std::size_t sampleOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, sampleOffset) == 0x8B000045u);
        require(readU32(patched, sampleOffset + 4) == 0x800000C2u);
        require(readU32(patched, sampleOffset + 8) == 0x00155543u);
        require(readU32(patched, sampleOffset + 12) == 0x001000F2u);
        require(readU32(patched, sampleOffset + 16) == 6);
        constexpr std::size_t outputOffset =
            sampleOffset + 11 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x09000032u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 8) == 0);
        require(readU32(patched, outputOffset + 12) == 0x00100006u);
        require(readU32(patched, outputOffset + 16) == 0);
        require(readU32(patched, outputOffset + 20) == 0x00100796u);
        require(readU32(patched, outputOffset + 24) == 0);
        require(readU32(patched, outputOffset + 28) == 0x00100246u);
        require(readU32(patched, outputOffset + 32) == 2);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            patched,
            rejected));
        require(rejected.empty());
        auto corrupted = fixture;
        constexpr std::size_t stockCameraDeclarationOffset = 48 + 8;
        corrupted[stockCameraDeclarationOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockEyeMatrixOffset =
            stockCameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        corrupted[stockEyeMatrixOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockCompressedMatrixOffset =
            stockEyeMatrixOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockCompressedMatrixOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockEyeLocalOffset =
            stockEyeMatrixOffset + 39 * sizeof(std::uint32_t);
        corrupted[stockEyeLocalOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockReconstructionOffset =
            stockEyeLocalOffset + 5 * sizeof(std::uint32_t);
        corrupted[stockReconstructionOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockReflectionDotOffset =
            stockReconstructionOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockReflectionDotOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockCubemapSampleOffset =
            stockReflectionDotOffset + 7 * sizeof(std::uint32_t);
        corrupted[stockCubemapSampleOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockSampleOffset =
            stockCubemapSampleOffset + 13 * sizeof(std::uint32_t);
        corrupted[stockSampleOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
        corrupted = fixture;
        constexpr std::size_t stockConditionalOutputOffset =
            stockSampleOffset + 11 * sizeof(std::uint32_t);
        corrupted[stockConditionalOutputOffset] ^= std::byte{ 1 };
        require(!gpfix::fixes::patchStockReflectionCompositeSurfaceAnchoredCubemap(
            corrupted,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsRegularRawSslr()
    {
        const auto fixture = makeReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawSslr(
            fixture,
            patched));
        require(patched.size() + 136 == fixture.size());
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) + 136 == oldShaderSize);
        require(readU32(patched, 36) + 136 == oldStatOffset);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        constexpr std::size_t sampleOffset = cameraDeclarationOffset +
            (4 + 7 + 32 + 5 + 7 + 7) * sizeof(std::uint32_t);
        require(readU32(patched, sampleOffset) == 0x08000036u);
        require(readU32(patched, sampleOffset + 4) == 0x00100072u);
        require(readU32(patched, sampleOffset + 8) == 4);
        constexpr std::size_t blendOffset =
            sampleOffset + 8 * sizeof(std::uint32_t);
        require(readU32(patched, blendOffset) == 0x08000038u);
        require(readU32(patched, blendOffset + 4) == 0x00100072u);
        require(readU32(patched, blendOffset + 16) == 5);
        constexpr std::size_t outputOffset =
            blendOffset + 8 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x05000036u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 16) == 4);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawSslr(
            patched,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsConditionalRawSslr()
    {
        const auto fixture = makeConditionalReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawSslr(
            fixture,
            patched));
        require(patched.size() + 4 == fixture.size());
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) + 4 == oldShaderSize);
        require(readU32(patched, 36) + 4 == oldStatOffset);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        constexpr std::size_t sslrSampleOffset = cameraDeclarationOffset +
            (4 + 7 + 32 + 5 + 7 + 7 + 13) * sizeof(std::uint32_t);
        require(readU32(patched, sslrSampleOffset) == 0x8B000045u);
        constexpr std::size_t outputOffset =
            sslrSampleOffset + 11 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x08000038u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 16) == 6);
        require(readU32(patched, outputOffset + 20) == 0x00208006u);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawSslr(
            patched,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsRegularRawCubemap()
    {
        const auto fixture = makeReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawCubemap(
            fixture,
            patched));
        require(patched.size() == fixture.size() + 484);
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) == oldShaderSize + 484);
        require(readU32(patched, 36) == oldStatOffset + 484);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        require(readU32(patched, cameraDeclarationOffset + 12) == 61);
        constexpr std::size_t eyeMatrixOffset =
            cameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        constexpr std::size_t compressedMatrixOffset =
            eyeMatrixOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, compressedMatrixOffset + 20) == 32);
        require(readU32(patched, compressedMatrixOffset + 116) == 35);
        constexpr std::size_t surfaceSetupOffset =
            eyeMatrixOffset + (39 + 5) * sizeof(std::uint32_t);
        constexpr std::size_t reflectionDotOffset =
            surfaceSetupOffset + (95 + 7 + 63) * sizeof(std::uint32_t);
        constexpr std::size_t cubemapSampleOffset =
            reflectionDotOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        constexpr std::size_t outputOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x05000036u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 12) == 0x00100246u);
        require(readU32(patched, outputOffset + 16) == 4);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawCubemap(
            patched,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsConditionalRawCubemap()
    {
        const auto fixture = makeConditionalReflectionCompositePatchFixture();
        const auto oldShaderSize = readU32(fixture, 44);
        const auto oldStatOffset = readU32(fixture, 36);
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawCubemap(
            fixture,
            patched));
        require(patched.size() == fixture.size() + 592);
        require(readU32(patched, 24) == patched.size());
        require(readU32(patched, 44) == oldShaderSize + 592);
        require(readU32(patched, 36) == oldStatOffset + 592);

        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        constexpr std::size_t eyeMatrixOffset =
            cameraDeclarationOffset + 4 * sizeof(std::uint32_t);
        constexpr std::size_t surfaceSetupOffset =
            eyeMatrixOffset + (39 + 5) * sizeof(std::uint32_t);
        constexpr std::size_t reflectionDotOffset =
            surfaceSetupOffset + (95 + 7 + 63) * sizeof(std::uint32_t);
        constexpr std::size_t cubemapSampleOffset =
            reflectionDotOffset + 7 * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        constexpr std::size_t stageOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, stageOffset) == 0x05000036u);
        require(readU32(patched, stageOffset + 4) == 0x001000F2u);
        require(readU32(patched, stageOffset + 8) == 6);
        require(readU32(patched, stageOffset + 12) == 0x00100386u);
        require(readU32(patched, stageOffset + 16) == 5);
        constexpr std::size_t outputOffset =
            stageOffset + 5 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x05000036u);
        require(readU32(patched, outputOffset + 4) == 0x00102072u);
        require(readU32(patched, outputOffset + 16) == 6);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawCubemap(
            patched,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsRegularRawStockCubemap()
    {
        const auto fixture = makeReflectionCompositePatchFixture();
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawStockCubemap(
            fixture,
            patched));
        require(patched.size() + 148 == fixture.size());
        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        require(readU32(patched, cameraDeclarationOffset + 12) == 45);
        constexpr std::size_t cubemapSampleOffset = cameraDeclarationOffset +
            (4 + 7 + 32 + 5 + 7 + 7) * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        constexpr std::size_t outputOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x05000036u);
        require(readU32(patched, outputOffset + 16) == 4);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawStockCubemap(
            patched,
            rejected));
        require(rejected.empty());
    }

    void testReflectionCompositePatchOutputsConditionalRawStockCubemap()
    {
        const auto fixture = makeConditionalReflectionCompositePatchFixture();
        std::vector<std::byte> patched;
        require(gpfix::fixes::patchStockReflectionCompositeRawStockCubemap(
            fixture,
            patched));
        require(patched.size() + 40 == fixture.size());
        constexpr std::size_t cameraDeclarationOffset = 48 + 8;
        require(readU32(patched, cameraDeclarationOffset + 12) == 61);
        constexpr std::size_t cubemapSampleOffset = cameraDeclarationOffset +
            (4 + 7 + 32 + 5 + 7 + 7) * sizeof(std::uint32_t);
        require(readU32(patched, cubemapSampleOffset) == 0x8D000048u);
        constexpr std::size_t stageOffset =
            cubemapSampleOffset + 13 * sizeof(std::uint32_t);
        require(readU32(patched, stageOffset) == 0x05000036u);
        require(readU32(patched, stageOffset + 16) == 5);
        constexpr std::size_t outputOffset =
            stageOffset + 5 * sizeof(std::uint32_t);
        require(readU32(patched, outputOffset) == 0x05000036u);
        require(readU32(patched, outputOffset + 16) == 6);

        std::vector<std::byte> rejected;
        require(!gpfix::fixes::patchStockReflectionCompositeRawStockCubemap(
            patched,
            rejected));
        require(rejected.empty());
    }

}

int main()
{
    testIdentityIsStableAndIncludesDxbcChecksum();
    testCatalogRegistrationLookupAndPointerReuse();
    testCatalogFailsClosedAtFixedCapacity();
    testSaoBlurReplacementRequiresTheCompleteStockIdentity();
    testSaoRawAoReplacementRequiresTheCompleteStockIdentity();
    testSslrBlurVertexReplacementRequiresTheCompleteStockIdentity();
    testSslrPrepassReplacementRequiresTheCompleteStockIdentity();
    testSslrRaytraceReplacementRequiresTheCompleteStockIdentity();
    testReflectionCompositeFamilyRequiresCompleteStockIdentities();
    testFocusShadowCaptureRequiresTheCompleteStockIdentity();
    testSslrRaytracePatchRebuildsAndChecksumsTheContainer();
    testReflectionCompositePatchReloadsRegularSurfaceMatrices();
    testReflectionCompositePatchReloadsConditionalSurfaceMatrices();
    testReflectionCompositePatchOutputsRegularRawSslr();
    testReflectionCompositePatchOutputsConditionalRawSslr();
    testReflectionCompositePatchOutputsRegularRawCubemap();
    testReflectionCompositePatchOutputsConditionalRawCubemap();
    testReflectionCompositePatchOutputsRegularRawStockCubemap();
    testReflectionCompositePatchOutputsConditionalRawStockCubemap();
    return 0;
}
