#include "diagnostics/ShaderCatalog.h"
#include "fixes/SaoFix.h"
#include "fixes/SslrFix.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>

using gpfix::diagnostics::ShaderCatalog;
using gpfix::diagnostics::ShaderSemantic;
using gpfix::diagnostics::ShaderStage;
using gpfix::diagnostics::identifyShader;
using gpfix::fixes::isStockSaoBlurH;
using gpfix::fixes::isStockSaoRawAo;
using gpfix::fixes::isStockSslrBlurHVertex;
using gpfix::fixes::isStockSslrPrepassPixel;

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
    return 0;
}
