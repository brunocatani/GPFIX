#include "PCH.h"

#include "render/D3D11Probe.h"

#include "diagnostics/FocusShadowCapture.h"
#include "diagnostics/ShadowPhase0Profiler.h"
#include "diagnostics/ShaderCatalog.h"
#include "fixes/FocusShadowResourceFix.h"
#include "fixes/GtaoPipeline.h"
#include "fixes/ReflectionCompositeFix.h"
#include "fixes/SaoFix.h"
#include "fixes/SslrFix.h"
#include "fixes/SslrWorldRadiance.h"
#include "fixes/WaterReflectionFix.h"
#include "fixes/WaterReflectionResources.h"
#include "fixes/WorldFrustumFix.h"
#include "runtime/VisualFeatureController.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <dxgi.h>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>

namespace gpfix::render
{
    namespace
    {
        using D3D11CreateDeviceAndSwapChainFunction = HRESULT(WINAPI*)(
            IDXGIAdapter*,
            D3D_DRIVER_TYPE,
            HMODULE,
            UINT,
            const D3D_FEATURE_LEVEL*,
            UINT,
            UINT,
            const DXGI_SWAP_CHAIN_DESC*,
            IDXGISwapChain**,
            ID3D11Device**,
            D3D_FEATURE_LEVEL*,
            ID3D11DeviceContext**);
        using CreatePixelShaderFunction = HRESULT(STDMETHODCALLTYPE*)(
            ID3D11Device*,
            const void*,
            SIZE_T,
            ID3D11ClassLinkage*,
            ID3D11PixelShader**);
        using CreateVertexShaderFunction = HRESULT(STDMETHODCALLTYPE*)(
            ID3D11Device*,
            const void*,
            SIZE_T,
            ID3D11ClassLinkage*,
            ID3D11VertexShader**);
        using CreateComputeShaderFunction = HRESULT(STDMETHODCALLTYPE*)(
            ID3D11Device*,
            const void*,
            SIZE_T,
            ID3D11ClassLinkage*,
            ID3D11ComputeShader**);
        using PSSetShaderFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            ID3D11PixelShader*,
            ID3D11ClassInstance* const*,
            UINT);
        using VSSetShaderFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            ID3D11VertexShader*,
            ID3D11ClassInstance* const*,
            UINT);
        using CSSetShaderFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            ID3D11ComputeShader*,
            ID3D11ClassInstance* const*,
            UINT);
        using DrawIndexedFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, UINT, UINT, INT);
        using DrawFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, UINT, UINT);
        using DrawIndexedInstancedFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
        using DrawInstancedFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
        using DispatchFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, UINT, UINT, UINT);
        using MapFunction = HRESULT(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            ID3D11Resource*,
            UINT,
            D3D11_MAP,
            UINT,
            D3D11_MAPPED_SUBRESOURCE*);
        using UnmapFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*, ID3D11Resource*, UINT);
        using OMSetRenderTargetsFunction = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            ID3D11RenderTargetView* const*,
            ID3D11DepthStencilView*);
        using OMSetRenderTargetsAndUnorderedAccessViewsFunction =
            void(STDMETHODCALLTYPE*)(
                ID3D11DeviceContext*,
                UINT,
                ID3D11RenderTargetView* const*,
                ID3D11DepthStencilView*,
                UINT,
                UINT,
                ID3D11UnorderedAccessView* const*,
                const UINT*);

        // ID3D11Device and ID3D11DeviceContext ABI indices, verified against
        // the local Windows SDK d3d11.h declarations used by this build.
        constexpr std::size_t kCreateVertexShaderVtableIndex = 12;
        constexpr std::size_t kCreatePixelShaderVtableIndex = 15;
        constexpr std::size_t kCreateComputeShaderVtableIndex = 18;
        constexpr std::size_t kPSSetShaderVtableIndex = 9;
        constexpr std::size_t kVSSetShaderVtableIndex = 11;
        constexpr std::size_t kDrawIndexedVtableIndex = 12;
        constexpr std::size_t kDrawVtableIndex = 13;
        constexpr std::size_t kMapVtableIndex = 14;
        constexpr std::size_t kUnmapVtableIndex = 15;
        constexpr std::size_t kDrawIndexedInstancedVtableIndex = 20;
        constexpr std::size_t kDrawInstancedVtableIndex = 21;
        constexpr std::size_t kOMSetRenderTargetsVtableIndex = 33;
        constexpr std::size_t
            kOMSetRenderTargetsAndUnorderedAccessViewsVtableIndex = 34;
        constexpr std::size_t kDispatchVtableIndex = 41;
        constexpr std::size_t kCSSetShaderVtableIndex = 69;

        struct DetourPatchIdentity
        {
            const std::byte* patchAddress{};
            const void* destination{};
        };

        struct MethodDetour
        {
            const char* name{};
            void* target{};
            void* hook{};
            void* trampoline{};
            DetourPatchIdentity patch{};
            bool created{};
        };

        diagnostics::ShaderCatalog shaderCatalog;
        D3D11CreateDeviceAndSwapChainFunction
            originalCreateDeviceAndSwapChain{};
        CreateVertexShaderFunction originalCreateVertexShader{};
        CreatePixelShaderFunction originalCreatePixelShader{};
        CreateComputeShaderFunction originalCreateComputeShader{};
        PSSetShaderFunction originalPSSetShader{};
        VSSetShaderFunction originalVSSetShader{};
        CSSetShaderFunction originalCSSetShader{};
        DrawIndexedFunction originalDrawIndexed{};
        DrawFunction originalDraw{};
        DrawIndexedInstancedFunction originalDrawIndexedInstanced{};
        DrawInstancedFunction originalDrawInstanced{};
        DispatchFunction originalDispatch{};
        MapFunction originalMap{};
        UnmapFunction originalUnmap{};
        OMSetRenderTargetsFunction originalOMSetRenderTargets{};
        OMSetRenderTargetsAndUnorderedAccessViewsFunction
            originalOMSetRenderTargetsAndUnorderedAccessViews{};
        std::atomic_bool importInstalled{};
        std::atomic_bool deviceCaptured{};
        std::atomic_bool methodHooksInstalled{};
        std::atomic_bool reporterStarted{};
        std::atomic_uint64_t deviceCreationCalls{};
        std::atomic_uint64_t saoRawAoReplacementAttempts{};
        std::atomic_uint64_t saoRawAoReplacementAccepted{};
        std::atomic_uint64_t saoRawAoStockFallbacks{};
        std::atomic_uint64_t saoBlurReplacementAttempts{};
        std::atomic_uint64_t saoBlurReplacementAccepted{};
        std::atomic_uint64_t saoBlurStockFallbacks{};
        std::atomic_bool hbaoShaderFallbackReported{};
        std::atomic_uint64_t sslrBlurVertexReplacementAttempts{};
        std::atomic_uint64_t sslrBlurVertexReplacementAccepted{};
        std::atomic_uint64_t sslrBlurVertexStockFallbacks{};
        std::atomic_uint64_t sslrPrepassReplacementAttempts{};
        std::atomic_uint64_t sslrPrepassReplacementAccepted{};
        std::atomic_uint64_t sslrPrepassStockFallbacks{};
        std::atomic_uint64_t sslrRaytraceReplacementAttempts{};
        std::atomic_uint64_t sslrRaytraceReplacementAccepted{};
        std::atomic_uint64_t sslrRaytraceStockFallbacks{};
        std::atomic_uint64_t reflectionCompositeReplacementAttempts{};
        std::atomic_uint64_t reflectionCompositeReplacementAccepted{};
        std::atomic_uint64_t reflectionCompositeStockFallbacks{};
        std::atomic_uint64_t waterReflectionReplacementAttempts{};
        std::atomic_uint64_t waterReflectionReplacementAccepted{};
        std::atomic_uint64_t waterReflectionStockFallbacks{};
        std::atomic_bool focusShadowCaptureReported{};
        void** deviceCreationImportCell{};
        void* deviceCreationImportReplacement{};
        std::array<MethodDetour, 15> methodDetours{};
        thread_local diagnostics::ShaderRecord* activePixelShader{};
        thread_local diagnostics::ShaderRecord* activeComputeShader{};
        thread_local bool activeCorrectedFarWater{};
        thread_local bool activeStandaloneGtao{};
        thread_local bool executingPrivateGtao{};

        template <class Shader, std::size_t VariantCount,
            std::size_t Capacity>
        class ShaderVariantRegistry final
        {
        public:
            [[nodiscard]] bool publish(
                Shader* engineShader,
                const std::array<Shader*, VariantCount>& variants) noexcept
            {
                if (!engineShader || std::ranges::any_of(
                        variants,
                        [](const auto* shader) noexcept {
                            return shader == nullptr;
                        })) {
                    return false;
                }
                auto* const busy = reinterpret_cast<Shader*>(
                    std::uintptr_t{ 1 });
                for (auto& entry : entries_) {
                    auto* expected = static_cast<Shader*>(nullptr);
                    if (!entry.key.compare_exchange_strong(
                            expected,
                            busy,
                            std::memory_order_acq_rel)) {
                        if (expected == engineShader) {
                            return false;
                        }
                        continue;
                    }
                    for (auto* shader : variants) {
                        shader->AddRef();
                    }
                    entry.variants = variants;
                    entry.key.store(engineShader, std::memory_order_release);
                    return true;
                }
                return false;
            }

            [[nodiscard]] Shader* select(
                Shader* engineShader,
                const std::size_t variant) const noexcept
            {
                if (!engineShader || variant >= VariantCount) {
                    return engineShader;
                }
                for (const auto& entry : entries_) {
                    if (entry.key.load(std::memory_order_acquire) ==
                        engineShader) {
                        return entry.variants[variant];
                    }
                }
                return engineShader;
            }

            [[nodiscard]] bool contains(
                Shader* engineShader) const noexcept
            {
                if (!engineShader) {
                    return false;
                }
                return std::ranges::any_of(
                    entries_,
                    [engineShader](const Entry& entry) noexcept {
                        return entry.key.load(std::memory_order_acquire) ==
                            engineShader;
                    });
            }

        private:
            struct Entry final
            {
                std::atomic<Shader*> key{};
                std::array<Shader*, VariantCount> variants{};
            };

            std::array<Entry, Capacity> entries_{};
        };

        enum class SslrVariant : std::size_t
        {
            fixed,
            stock,
        };

        enum class SaoVariant : std::size_t
        {
            correctedSao,
            hbao,
            stock,
        };

        enum class CompositeVariant : std::size_t
        {
            stock,
            corrected,
            rawSslr,
            rawCubemap,
            rawStockCubemap,
        };

        enum class WaterReflectionVariant : std::size_t
        {
            corrected,
            rayDirection,
            stock,
        };

        ShaderVariantRegistry<ID3D11VertexShader, 2, 16>
            sslrVertexVariants;
        ShaderVariantRegistry<ID3D11PixelShader, 2, 32>
            sslrPixelVariants;
        ShaderVariantRegistry<ID3D11PixelShader, 5, 32>
            reflectionCompositeVariants;
        ShaderVariantRegistry<ID3D11PixelShader, 3, 16>
            closeWaterReflectionVariants;
        ShaderVariantRegistry<ID3D11PixelShader, 3, 16>
            farWaterReflectionVariants;
        ShaderVariantRegistry<ID3D11ComputeShader, 3, 16>
            saoComputeVariants;
        ShaderVariantRegistry<ID3D11ComputeShader, 1, 16>
            saoRawAoOwners;

        struct FunctionRange
        {
            std::uintptr_t firstRva{};
            std::uintptr_t lastRva{};
            diagnostics::ShaderSemantic semantic{
                diagnostics::ShaderSemantic::unknown
            };
        };

        // Fallout4VR.exe 1.2.72.0 Ghidra authority. These are the complete
        // vfunction5 bodies for the four SSLR shader classes. vfunction5 calls
        // the engine's technique lookup/bind before configuring resources, so
        // one of these frames remains live when ID3D11DeviceContext::PSSetShader
        // is reached. PluginMain's executable-version gate runs before this
        // diagnostic can be installed.
        constexpr std::array kSslrBindingFrames{
            FunctionRange{
                0x027DE930,
                0x027DEC05,
                diagnostics::ShaderSemantic::sslrBlurH },
            FunctionRange{
                0x027DEC10,
                0x027DEDBF,
                diagnostics::ShaderSemantic::sslrBlurV },
            FunctionRange{
                0x027DEDC0,
                0x027DF2A9,
                diagnostics::ShaderSemantic::sslrPrepass },
            FunctionRange{
                0x027DF2B0,
                0x027DF780,
                diagnostics::ShaderSemantic::sslrRaytracing },
        };

        struct SaoReplacementCounters
        {
            std::atomic_uint64_t* attempts{};
            std::atomic_uint64_t* accepted{};
            std::atomic_uint64_t* fallbacks{};
        };

        [[nodiscard]] SaoReplacementCounters saoReplacementCounters(
            fixes::SaoShaderReplacement replacement) noexcept
        {
            switch (replacement) {
            case fixes::SaoShaderReplacement::rawAo:
                return {
                    &saoRawAoReplacementAttempts,
                    &saoRawAoReplacementAccepted,
                    &saoRawAoStockFallbacks,
                };
            case fixes::SaoShaderReplacement::horizontalBlur:
                return {
                    &saoBlurReplacementAttempts,
                    &saoBlurReplacementAccepted,
                    &saoBlurStockFallbacks,
                };
            case fixes::SaoShaderReplacement::none:
            default:
                return {};
            }
        }

        struct SslrReplacementCounters
        {
            std::atomic_uint64_t* attempts{};
            std::atomic_uint64_t* accepted{};
            std::atomic_uint64_t* fallbacks{};
        };

        [[nodiscard]] SslrReplacementCounters sslrReplacementCounters(
            fixes::SslrShaderReplacement replacement) noexcept
        {
            switch (replacement) {
            case fixes::SslrShaderReplacement::prepassPixel:
                return {
                    &sslrPrepassReplacementAttempts,
                    &sslrPrepassReplacementAccepted,
                    &sslrPrepassStockFallbacks,
                };
            case fixes::SslrShaderReplacement::raytracePixel:
                return {
                    &sslrRaytraceReplacementAttempts,
                    &sslrRaytraceReplacementAccepted,
                    &sslrRaytraceStockFallbacks,
                };
            case fixes::SslrShaderReplacement::horizontalBlurVertex:
            case fixes::SslrShaderReplacement::none:
            default:
                return {};
            }
        }

        [[nodiscard]] diagnostics::ShaderSemantic classifySslrBindingStack()
            noexcept
        {
            std::array<void*, 32> frames{};
            const auto frameCount = RtlCaptureStackBackTrace(
                0,
                static_cast<DWORD>(frames.size()),
                frames.data(),
                nullptr);
            const auto imageBase = reinterpret_cast<std::uintptr_t>(
                GetModuleHandleW(nullptr));
            if (!imageBase) {
                return diagnostics::ShaderSemantic::unknown;
            }
            for (USHORT frameIndex = 0; frameIndex < frameCount;
                 ++frameIndex) {
                const auto address = reinterpret_cast<std::uintptr_t>(
                    frames[frameIndex]);
                if (address < imageBase) {
                    continue;
                }
                const auto rva = address - imageBase;
                for (const auto& range : kSslrBindingFrames) {
                    if (rva >= range.firstRva && rva <= range.lastRva) {
                        return range.semantic;
                    }
                }
            }
            return diagnostics::ShaderSemantic::unknown;
        }

        void classifyPixelShaderBinding(
            diagnostics::ShaderRecord& record) noexcept
        {
            std::uint8_t expected{};
            if (!record.semanticProbeState.compare_exchange_strong(
                    expected,
                    1,
                    std::memory_order_acq_rel)) {
                return;
            }
            record.semantic.store(
                classifySslrBindingStack(),
                std::memory_order_release);
            record.semanticProbeState.store(2, std::memory_order_release);
        }

        [[nodiscard]] const char* shaderSemanticName(
            diagnostics::ShaderSemantic semantic) noexcept
        {
            switch (semantic) {
            case diagnostics::ShaderSemantic::sslrBlurH:
                return "SSLRBlurH";
            case diagnostics::ShaderSemantic::sslrBlurV:
                return "SSLRBlurV";
            case diagnostics::ShaderSemantic::sslrPrepass:
                return "SSLRPrepass";
            case diagnostics::ShaderSemantic::sslrRaytracing:
                return "SSLRRaytracing";
            case diagnostics::ShaderSemantic::unknown:
            default:
                return "unknown";
            }
        }

        [[nodiscard]] bool isReadableRange(
            const void* address,
            std::size_t size) noexcept
        {
            if (!address || !size) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto begin = reinterpret_cast<std::uintptr_t>(address);
            const auto regionBegin =
                reinterpret_cast<std::uintptr_t>(information.BaseAddress);
            return begin >= regionBegin && size <= UINTPTR_MAX - begin &&
                information.RegionSize <= UINTPTR_MAX - regionBegin &&
                begin + size <= regionBegin + information.RegionSize;
        }

        [[nodiscard]] bool isExecutableAddress(const void* address) noexcept
        {
            if (!address) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            constexpr DWORD executableProtection =
                PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                PAGE_EXECUTE_WRITECOPY;
            return (information.Protect & executableProtection) != 0;
        }

        [[nodiscard]] HMODULE moduleForAddress(const void* address) noexcept
        {
            HMODULE module{};
            if (!address || !GetModuleHandleExA(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(address),
                    &module)) {
                return nullptr;
            }
            return module;
        }

        [[nodiscard]] bool addressBelongsToModule(
            const void* address,
            HMODULE expectedModule) noexcept
        {
            return expectedModule && moduleForAddress(address) == expectedModule;
        }

        [[nodiscard]] bool patchPointer(
            void** target,
            void* expected,
            void* replacement) noexcept
        {
            if (!target || !expected || !replacement || *target != expected) {
                return false;
            }
            DWORD oldProtection{};
            if (!VirtualProtect(
                    target,
                    sizeof(*target),
                    PAGE_READWRITE,
                    &oldProtection)) {
                return false;
            }
            const auto* observed = InterlockedCompareExchangePointer(
                target,
                replacement,
                expected);
            auto installed = observed == expected;
            DWORD restoredProtection{};
            auto restored = VirtualProtect(
                target,
                sizeof(*target),
                oldProtection,
                &restoredProtection);
            if (installed && !restored) {
                (void)InterlockedCompareExchangePointer(
                    target,
                    expected,
                    replacement);
                installed = false;
                restored = VirtualProtect(
                    target,
                    sizeof(*target),
                    oldProtection,
                    &restoredProtection);
            }
            FlushInstructionCache(GetCurrentProcess(), target, sizeof(*target));
            return installed && restored != FALSE;
        }

        [[nodiscard]] bool addRelativeDisplacement(
            std::uintptr_t nextInstruction,
            std::int32_t displacement,
            std::uintptr_t& destination) noexcept
        {
            if (displacement >= 0) {
                const auto positive = static_cast<std::uintptr_t>(displacement);
                if (positive > UINTPTR_MAX - nextInstruction) {
                    return false;
                }
                destination = nextInstruction + positive;
                return true;
            }
            const auto magnitude = static_cast<std::uintptr_t>(
                -static_cast<std::int64_t>(displacement));
            if (magnitude > nextInstruction) {
                return false;
            }
            destination = nextInstruction - magnitude;
            return true;
        }

        [[nodiscard]] bool captureMinHookPatchIdentity(
            const void* target,
            DetourPatchIdentity& identity) noexcept;

        [[nodiscard]] bool detourPatchOwned(
            const MethodDetour& detour) noexcept
        {
            DetourPatchIdentity current{};
            return detour.created && detour.patch.patchAddress &&
                detour.patch.destination &&
                captureMinHookPatchIdentity(detour.target, current) &&
                current.patchAddress == detour.patch.patchAddress &&
                current.destination == detour.patch.destination;
        }

        [[nodiscard]] bool captureMinHookPatchIdentity(
            const void* target,
            DetourPatchIdentity& identity) noexcept
        {
            identity = {};
            if (!isReadableRange(target, 5)) {
                return false;
            }
            auto* entry = static_cast<const std::byte*>(target);
            const std::byte* patch = entry;
            if (entry[0] == std::byte{ 0xEB }) {
                std::int8_t displacement{};
                std::memcpy(&displacement, entry + 1, sizeof(displacement));
                if (displacement != -7 ||
                    reinterpret_cast<std::uintptr_t>(entry) < 5) {
                    return false;
                }
                patch = entry - 5;
                if (!isReadableRange(patch, 5)) {
                    return false;
                }
            }
            if (patch[0] != std::byte{ 0xE9 }) {
                return false;
            }
            std::int32_t displacement{};
            std::memcpy(&displacement, patch + 1, sizeof(displacement));
            const auto patchAddress =
                reinterpret_cast<std::uintptr_t>(patch);
            std::uintptr_t destination{};
            if (patchAddress > UINTPTR_MAX - 5 ||
                !addRelativeDisplacement(
                    patchAddress + 5,
                    displacement,
                    destination) ||
                !isExecutableAddress(reinterpret_cast<const void*>(destination))) {
                return false;
            }
            identity = {
                .patchAddress = patch,
                .destination = reinterpret_cast<const void*>(destination),
            };
            return true;
        }

        [[nodiscard]] void** findMainModuleImport(
            const char* importedModule,
            const char* importedFunction) noexcept
        {
            auto* image = reinterpret_cast<std::byte*>(GetModuleHandleW(nullptr));
            if (!isReadableRange(image, sizeof(IMAGE_DOS_HEADER))) {
                return nullptr;
            }
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
                return nullptr;
            }
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                image + dos->e_lfanew);
            if (!isReadableRange(nt, sizeof(*nt)) ||
                nt->Signature != IMAGE_NT_SIGNATURE ||
                nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
                return nullptr;
            }
            const auto imageSize = nt->OptionalHeader.SizeOfImage;
            const auto& directory =
                nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
            if (!directory.VirtualAddress ||
                directory.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR) ||
                directory.VirtualAddress > imageSize ||
                directory.Size > imageSize - directory.VirtualAddress) {
                return nullptr;
            }
            auto rvaInImage = [imageSize](std::uint64_t rva,
                                      std::size_t size) noexcept {
                return rva != 0 && rva <= imageSize && size <= imageSize - rva;
            };

            auto* descriptors = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(
                image + directory.VirtualAddress);
            const auto descriptorCount =
                directory.Size / sizeof(IMAGE_IMPORT_DESCRIPTOR);
            for (std::size_t descriptorIndex = 0;
                 descriptorIndex < descriptorCount;
                 ++descriptorIndex) {
                const auto& descriptor = descriptors[descriptorIndex];
                if (!descriptor.Name) {
                    break;
                }
                if (!rvaInImage(descriptor.Name, 1) ||
                    !descriptor.OriginalFirstThunk ||
                    !descriptor.FirstThunk) {
                    continue;
                }
                const auto* moduleName = reinterpret_cast<const char*>(
                    image + descriptor.Name);
                if (_stricmp(moduleName, importedModule) != 0) {
                    continue;
                }
                for (std::size_t thunkIndex = 0; thunkIndex < 65536;
                     ++thunkIndex) {
                    const auto thunkOffset =
                        thunkIndex * sizeof(IMAGE_THUNK_DATA64);
                    const auto nameRva = static_cast<std::uint64_t>(
                        descriptor.OriginalFirstThunk) + thunkOffset;
                    const auto addressRva = static_cast<std::uint64_t>(
                        descriptor.FirstThunk) + thunkOffset;
                    if (!rvaInImage(nameRva, sizeof(IMAGE_THUNK_DATA64)) ||
                        !rvaInImage(addressRva, sizeof(IMAGE_THUNK_DATA64))) {
                        return nullptr;
                    }
                    auto* nameThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(
                        image + nameRva);
                    auto* addressThunk = reinterpret_cast<IMAGE_THUNK_DATA64*>(
                        image + addressRva);
                    if (!nameThunk->u1.AddressOfData) {
                        break;
                    }
                    if (IMAGE_SNAP_BY_ORDINAL64(nameThunk->u1.Ordinal) ||
                        !rvaInImage(
                            nameThunk->u1.AddressOfData,
                            sizeof(IMAGE_IMPORT_BY_NAME))) {
                        continue;
                    }
                    const auto* imported =
                        reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(
                            image + nameThunk->u1.AddressOfData);
                    if (std::strcmp(
                            reinterpret_cast<const char*>(imported->Name),
                            importedFunction) == 0) {
                        return reinterpret_cast<void**>(
                            &addressThunk->u1.Function);
                    }
                }
            }
            return nullptr;
        }

        [[nodiscard]] diagnostics::ResourceDescription describeView(
            ID3D11View* view,
            std::uint32_t slot,
            DXGI_FORMAT viewFormat,
            std::uint32_t viewDimension) noexcept
        {
            diagnostics::ResourceDescription description{
                .slot = slot,
                .viewFormat = static_cast<std::uint32_t>(viewFormat),
                .viewDimension = viewDimension,
                .present = view != nullptr,
            };
            if (!view) {
                return description;
            }
            ID3D11Resource* resource = nullptr;
            view->GetResource(&resource);
            if (!resource) {
                return description;
            }
            D3D11_RESOURCE_DIMENSION dimension{};
            resource->GetType(&dimension);
            if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
                ID3D11Texture2D* texture = nullptr;
                if (SUCCEEDED(resource->QueryInterface(
                        __uuidof(ID3D11Texture2D),
                        reinterpret_cast<void**>(&texture))) &&
                    texture) {
                    D3D11_TEXTURE2D_DESC textureDescription{};
                    texture->GetDesc(&textureDescription);
                    description.resourceFormat = static_cast<std::uint32_t>(
                        textureDescription.Format);
                    description.width = textureDescription.Width;
                    description.height = textureDescription.Height;
                    description.arraySize = textureDescription.ArraySize;
                    description.sampleCount =
                        textureDescription.SampleDesc.Count;
                    texture->Release();
                }
            }
            resource->Release();
            return description;
        }

        [[nodiscard]] diagnostics::ResourceDescription describe(
            ID3D11ShaderResourceView* view,
            std::uint32_t slot) noexcept
        {
            if (!view) {
                return { .slot = slot };
            }
            D3D11_SHADER_RESOURCE_VIEW_DESC description{};
            view->GetDesc(&description);
            return describeView(
                view,
                slot,
                description.Format,
                static_cast<std::uint32_t>(description.ViewDimension));
        }

        [[nodiscard]] diagnostics::ResourceDescription describe(
            ID3D11UnorderedAccessView* view,
            std::uint32_t slot) noexcept
        {
            if (!view) {
                return { .slot = slot };
            }
            D3D11_UNORDERED_ACCESS_VIEW_DESC description{};
            view->GetDesc(&description);
            return describeView(
                view,
                slot,
                description.Format,
                static_cast<std::uint32_t>(description.ViewDimension));
        }

        [[nodiscard]] diagnostics::ResourceDescription describe(
            ID3D11RenderTargetView* view) noexcept
        {
            if (!view) {
                return {};
            }
            D3D11_RENDER_TARGET_VIEW_DESC description{};
            view->GetDesc(&description);
            return describeView(
                view,
                0,
                description.Format,
                static_cast<std::uint32_t>(description.ViewDimension));
        }

        [[nodiscard]] diagnostics::ResourceDescription describe(
            ID3D11DepthStencilView* view) noexcept
        {
            if (!view) {
                return {};
            }
            D3D11_DEPTH_STENCIL_VIEW_DESC description{};
            view->GetDesc(&description);
            return describeView(
                view,
                0,
                description.Format,
                static_cast<std::uint32_t>(description.ViewDimension));
        }

        void capturePixelContract(
            ID3D11DeviceContext* context,
            diagnostics::ExecutionContract& contract) noexcept
        {
            std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE>
                viewports{};
            UINT viewportCount = static_cast<UINT>(viewports.size());
            context->RSGetViewports(&viewportCount, viewports.data());
            contract.viewportCount = viewportCount;
            if (viewportCount > 0) {
                const auto& viewport = viewports[0];
                contract.viewportX = viewport.TopLeftX;
                contract.viewportY = viewport.TopLeftY;
                contract.viewportWidth = viewport.Width;
                contract.viewportHeight = viewport.Height;
                contract.sideBySideViewport = viewport.Width >
                    viewport.Height * 1.5F;
            }

            ID3D11RenderTargetView* color = nullptr;
            ID3D11DepthStencilView* depth = nullptr;
            context->OMGetRenderTargets(1, &color, &depth);
            contract.colorTarget = describe(color);
            contract.depthTarget = describe(depth);
            if (color) {
                color->Release();
            }
            if (depth) {
                depth->Release();
            }

            std::array<ID3D11ShaderResourceView*,
                diagnostics::ExecutionContract::kMaxShaderResources>
                resources{};
            context->PSGetShaderResources(
                0,
                static_cast<UINT>(resources.size()),
                resources.data());
            for (std::size_t index = 0; index < resources.size(); ++index) {
                contract.shaderResources[index] = describe(
                    resources[index],
                    static_cast<std::uint32_t>(index));
                if (resources[index]) {
                    resources[index]->Release();
                }
            }
        }

        void captureComputeContract(
            ID3D11DeviceContext* context,
            diagnostics::ExecutionContract& contract,
            UINT x,
            UINT y,
            UINT z) noexcept
        {
            contract.dispatchX = x;
            contract.dispatchY = y;
            contract.dispatchZ = z;
            std::array<ID3D11ShaderResourceView*,
                diagnostics::ExecutionContract::kMaxShaderResources>
                resources{};
            context->CSGetShaderResources(
                0,
                static_cast<UINT>(resources.size()),
                resources.data());
            for (std::size_t index = 0; index < resources.size(); ++index) {
                contract.shaderResources[index] = describe(
                    resources[index],
                    static_cast<std::uint32_t>(index));
                if (resources[index]) {
                    resources[index]->Release();
                }
            }
            std::array<ID3D11UnorderedAccessView*,
                diagnostics::ExecutionContract::kMaxUnorderedAccessResources>
                unorderedAccess{};
            context->CSGetUnorderedAccessViews(
                0,
                static_cast<UINT>(unorderedAccess.size()),
                unorderedAccess.data());
            for (std::size_t index = 0; index < unorderedAccess.size(); ++index) {
                contract.unorderedAccessResources[index] = describe(
                    unorderedAccess[index],
                    static_cast<std::uint32_t>(index));
                if (unorderedAccess[index]) {
                    unorderedAccess[index]->Release();
                }
            }
        }

        void recordPixelExecution(
            ID3D11DeviceContext* context,
            const diagnostics::FocusShadowDrawCall& draw) noexcept
        {
            auto* record = activePixelShader;
            if (!record || !context) {
                return;
            }
            record->executions.fetch_add(1, std::memory_order_relaxed);
            if (diagnostics::isStockFocusShadowPixel(record->identity) &&
                diagnostics::focusShadowCaptureNeedsDrawContract()) {
                diagnostics::FocusShadowVertexShaderBinding vertexShader;
                ID3D11VertexShader* acquiredVertexShader{};
                context->VSGetShader(
                    &acquiredVertexShader,
                    nullptr,
                    nullptr);
                if (acquiredVertexShader) {
                    if (const auto* vertexRecord =
                            shaderCatalog.find(acquiredVertexShader);
                        vertexRecord &&
                        vertexRecord->stage ==
                            diagnostics::ShaderStage::vertex) {
                        vertexShader.present = true;
                        vertexShader.identity = vertexRecord->identity;
                    }
                    acquiredVertexShader->Release();
                }
                diagnostics::advanceFocusShadowCapture(
                    context,
                    draw,
                    vertexShader);
            }
            std::uint8_t expected{};
            if (record->captureState.compare_exchange_strong(
                    expected,
                    1,
                    std::memory_order_acq_rel)) {
                capturePixelContract(context, record->contract);
                record->captureState.store(2, std::memory_order_release);
            }
        }

        [[nodiscard]] bool activeStockFocusShadowPixel() noexcept
        {
            return activePixelShader &&
                diagnostics::isStockFocusShadowPixel(
                    activePixelShader->identity);
        }

        [[nodiscard]] bool activeSslrRaytracePixel() noexcept
        {
            return activePixelShader &&
                activePixelShader->semantic.load(std::memory_order_acquire) ==
                diagnostics::ShaderSemantic::sslrRaytracing;
        }

        void recordComputeExecution(
            ID3D11DeviceContext* context,
            UINT x,
            UINT y,
            UINT z) noexcept
        {
            auto* record = activeComputeShader;
            if (!record || !context) {
                return;
            }
            record->executions.fetch_add(1, std::memory_order_relaxed);
            std::uint8_t expected{};
            if (record->captureState.compare_exchange_strong(
                    expected,
                    1,
                    std::memory_order_acq_rel)) {
                captureComputeContract(context, record->contract, x, y, z);
                record->captureState.store(2, std::memory_order_release);
            }
        }

        HRESULT STDMETHODCALLTYPE hookCreateVertexShader(
            ID3D11Device* device,
            const void* bytecode,
            SIZE_T bytecodeLength,
            ID3D11ClassLinkage* linkage,
            ID3D11VertexShader** shader) noexcept
        {
            if (!originalCreateVertexShader) {
                return E_UNEXPECTED;
            }
            const auto selection = fixes::selectSslrVertexShader(
                bytecode,
                bytecodeLength);
            auto selectedBytecode = selection.data;
            auto selectedBytecodeLength = selection.size;
            if (selection.targeted()) {
                sslrBlurVertexReplacementAttempts.fetch_add(
                    1, std::memory_order_relaxed);
            }
            auto result = originalCreateVertexShader(
                device,
                selection.data,
                selection.size,
                linkage,
                shader);
            if (selection.replaced()) {
                if (SUCCEEDED(result)) {
                    ID3D11VertexShader* stockShader{};
                    const auto stockResult = originalCreateVertexShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        &stockShader);
                    const auto variantsPublished =
                        SUCCEEDED(stockResult) && stockShader && shader &&
                        *shader && sslrVertexVariants.publish(
                            *shader,
                            { *shader, stockShader });
                    if (variantsPublished) {
                        sslrBlurVertexReplacementAccepted.fetch_add(
                            1, std::memory_order_relaxed);
                        (void)shaderCatalog.registerShader(
                            stockShader,
                            diagnostics::ShaderStage::vertex,
                            bytecode,
                            bytecodeLength);
                    } else {
                        sslrBlurVertexStockFallbacks.fetch_add(
                            1, std::memory_order_relaxed);
                        if (shader && *shader) {
                            (*shader)->Release();
                            *shader = nullptr;
                        }
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreateVertexShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                    if (stockShader) {
                        stockShader->Release();
                    }
                } else {
                    sslrBlurVertexStockFallbacks.fetch_add(
                        1, std::memory_order_relaxed);
                    selectedBytecode = bytecode;
                    selectedBytecodeLength = bytecodeLength;
                    result = originalCreateVertexShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        shader);
                }
            } else if (selection.targeted()) {
                sslrBlurVertexStockFallbacks.fetch_add(
                    1, std::memory_order_relaxed);
            }
            if (SUCCEEDED(result) && shader && *shader) {
                (void)shaderCatalog.registerShader(
                    *shader,
                    diagnostics::ShaderStage::vertex,
                    selectedBytecode,
                    selectedBytecodeLength);
            }
            return result;
        }

        HRESULT STDMETHODCALLTYPE hookCreatePixelShader(
            ID3D11Device* device,
            const void* bytecode,
            SIZE_T bytecodeLength,
            ID3D11ClassLinkage* linkage,
            ID3D11PixelShader** shader) noexcept
        {
            if (!originalCreatePixelShader) {
                return E_UNEXPECTED;
            }
            std::vector<std::byte> patchStorage;
            const auto sslrSelection = fixes::selectSslrPixelShader(
                bytecode,
                bytecodeLength,
                patchStorage);
            const auto replacementCounters =
                sslrReplacementCounters(sslrSelection.replacement);
            if (sslrSelection.targeted()) {
                replacementCounters.attempts->fetch_add(
                    1, std::memory_order_relaxed);
                auto selectedBytecode = sslrSelection.data;
                auto selectedBytecodeLength = sslrSelection.size;
                auto result = originalCreatePixelShader(
                    device,
                    selectedBytecode,
                    selectedBytecodeLength,
                    linkage,
                    shader);
                if (sslrSelection.replaced() && SUCCEEDED(result) &&
                    shader && *shader) {
                    ID3D11PixelShader* stockShader{};
                    const auto stockResult = originalCreatePixelShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        &stockShader);
                    const auto variantsPublished =
                        SUCCEEDED(stockResult) && stockShader &&
                        sslrPixelVariants.publish(
                            *shader,
                            { *shader, stockShader });
                    if (variantsPublished) {
                        replacementCounters.accepted->fetch_add(
                            1, std::memory_order_relaxed);
                        (void)shaderCatalog.registerShader(
                            stockShader,
                            diagnostics::ShaderStage::pixel,
                            bytecode,
                            bytecodeLength);
                    } else {
                        replacementCounters.fallbacks->fetch_add(
                            1, std::memory_order_relaxed);
                        (*shader)->Release();
                        *shader = nullptr;
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreatePixelShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                    if (stockShader) {
                        stockShader->Release();
                    }
                } else {
                    replacementCounters.fallbacks->fetch_add(
                        1, std::memory_order_relaxed);
                    if (sslrSelection.replaced()) {
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreatePixelShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                }
                if (SUCCEEDED(result) && shader && *shader) {
                    (void)shaderCatalog.registerShader(
                        *shader,
                        diagnostics::ShaderStage::pixel,
                        selectedBytecode,
                        selectedBytecodeLength);
                }
                return result;
            }

            std::vector<std::byte> rawSslrCompositeStorage;
            std::vector<std::byte> rawCubemapCompositeStorage;
            std::vector<std::byte> rawStockCubemapCompositeStorage;
            std::vector<std::byte> correctedCompositeStorage;
            const auto rawSslrComposite =
                fixes::selectReflectionCompositePixelShader(
                    bytecode,
                    bytecodeLength,
                    fixes::ReflectionCompositeRuntimeMode::rawSslrIsolation,
                    rawSslrCompositeStorage);
            if (rawSslrComposite.targeted()) {
                reflectionCompositeReplacementAttempts.fetch_add(
                    1, std::memory_order_relaxed);
                const auto rawCubemapComposite =
                    fixes::selectReflectionCompositePixelShader(
                        bytecode,
                        bytecodeLength,
                        fixes::ReflectionCompositeRuntimeMode::
                            rawCubemapIsolation,
                        rawCubemapCompositeStorage);
                const auto rawStockCubemapComposite =
                    fixes::selectReflectionCompositePixelShader(
                        bytecode,
                        bytecodeLength,
                        fixes::ReflectionCompositeRuntimeMode::
                            rawStockCubemapIsolation,
                        rawStockCubemapCompositeStorage);
                const auto correctedComposite =
                    fixes::selectReflectionCompositePixelShader(
                        bytecode,
                        bytecodeLength,
                        fixes::ReflectionCompositeRuntimeMode::
                            correctedComposite,
                        correctedCompositeStorage);
                auto selectedBytecode = rawSslrComposite.data;
                auto selectedBytecodeLength = rawSslrComposite.size;
                auto result = rawSslrComposite.replaced() &&
                        rawCubemapComposite.replaced() &&
                        rawStockCubemapComposite.replaced() &&
                        correctedComposite.replaced() ?
                    originalCreatePixelShader(
                        device,
                        rawSslrComposite.data,
                        rawSslrComposite.size,
                        linkage,
                        shader) : E_FAIL;
                ID3D11PixelShader* rawCubemapShader{};
                ID3D11PixelShader* rawStockCubemapShader{};
                ID3D11PixelShader* correctedShader{};
                ID3D11PixelShader* stockShader{};
                HRESULT rawCubemapResult{ E_FAIL };
                HRESULT rawStockCubemapResult{ E_FAIL };
                HRESULT correctedResult{ E_FAIL };
                HRESULT stockResult{ E_FAIL };
                if (SUCCEEDED(result) && shader && *shader) {
                    rawCubemapResult = originalCreatePixelShader(
                        device,
                        rawCubemapComposite.data,
                        rawCubemapComposite.size,
                        linkage,
                        &rawCubemapShader);
                    rawStockCubemapResult = originalCreatePixelShader(
                        device,
                        rawStockCubemapComposite.data,
                        rawStockCubemapComposite.size,
                        linkage,
                        &rawStockCubemapShader);
                    correctedResult = originalCreatePixelShader(
                        device,
                        correctedComposite.data,
                        correctedComposite.size,
                        linkage,
                        &correctedShader);
                    stockResult = originalCreatePixelShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        &stockShader);
                }
                const auto variantsPublished =
                    SUCCEEDED(result) && shader && *shader &&
                    SUCCEEDED(rawCubemapResult) && rawCubemapShader &&
                    SUCCEEDED(rawStockCubemapResult) &&
                    rawStockCubemapShader &&
                    SUCCEEDED(correctedResult) && correctedShader &&
                    SUCCEEDED(stockResult) && stockShader &&
                    reflectionCompositeVariants.publish(
                        *shader,
                        { stockShader, correctedShader, *shader,
                            rawCubemapShader, rawStockCubemapShader });
                if (variantsPublished) {
                    reflectionCompositeReplacementAccepted.fetch_add(
                        1, std::memory_order_relaxed);
                    (void)shaderCatalog.registerShader(
                        correctedShader,
                        diagnostics::ShaderStage::pixel,
                        correctedComposite.data,
                        correctedComposite.size);
                    (void)shaderCatalog.registerShader(
                        rawCubemapShader,
                        diagnostics::ShaderStage::pixel,
                        rawCubemapComposite.data,
                        rawCubemapComposite.size);
                    (void)shaderCatalog.registerShader(
                        rawStockCubemapShader,
                        diagnostics::ShaderStage::pixel,
                        rawStockCubemapComposite.data,
                        rawStockCubemapComposite.size);
                    (void)shaderCatalog.registerShader(
                        stockShader,
                        diagnostics::ShaderStage::pixel,
                        bytecode,
                        bytecodeLength);
                } else {
                    reflectionCompositeStockFallbacks.fetch_add(
                        1, std::memory_order_relaxed);
                    if (shader && *shader) {
                        (*shader)->Release();
                        *shader = nullptr;
                    }
                    selectedBytecode = bytecode;
                    selectedBytecodeLength = bytecodeLength;
                    result = originalCreatePixelShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        shader);
                }
                if (correctedShader) {
                    correctedShader->Release();
                }
                if (rawCubemapShader) {
                    rawCubemapShader->Release();
                }
                if (rawStockCubemapShader) {
                    rawStockCubemapShader->Release();
                }
                if (stockShader) {
                    stockShader->Release();
                }
                if (SUCCEEDED(result) && shader && *shader) {
                    (void)shaderCatalog.registerShader(
                        *shader,
                        diagnostics::ShaderStage::pixel,
                        selectedBytecode,
                        selectedBytecodeLength);
                }
                return result;
            }

            std::vector<std::byte> waterPatchStorage;
            std::vector<std::byte> waterDiagnosticStorage;
            const auto waterSelection =
                fixes::selectWaterReflectionPixelShader(
                    bytecode,
                    bytecodeLength,
                    waterPatchStorage,
                    waterDiagnosticStorage);
            if (waterSelection.targeted()) {
                waterReflectionReplacementAttempts.fetch_add(
                    1,
                    std::memory_order_relaxed);
                auto selectedBytecode = waterSelection.data;
                auto selectedBytecodeLength = waterSelection.size;
                auto result = originalCreatePixelShader(
                    device,
                    selectedBytecode,
                    selectedBytecodeLength,
                    linkage,
                    shader);
                if (waterSelection.replaced() && SUCCEEDED(result) &&
                    shader && *shader) {
                    ID3D11PixelShader* stockShader{};
                    ID3D11PixelShader* diagnosticShader{};
                    const auto stockResult = originalCreatePixelShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        &stockShader);
                    auto diagnosticResult = E_NOINTERFACE;
                    if (waterSelection.diagnosticReplaced()) {
                        diagnosticResult = originalCreatePixelShader(
                            device,
                            waterSelection.diagnosticData,
                            waterSelection.diagnosticSize,
                            linkage,
                            &diagnosticShader);
                    }
                    auto* const publishedDiagnostic =
                        SUCCEEDED(diagnosticResult) && diagnosticShader ?
                            diagnosticShader : *shader;
                    auto& variants = waterSelection.replacement ==
                            fixes::WaterReflectionReplacement::
                                farPerEyeRaytrace ?
                        farWaterReflectionVariants :
                        closeWaterReflectionVariants;
                    const auto variantsPublished =
                        SUCCEEDED(stockResult) && stockShader &&
                        variants.publish(
                            *shader,
                            { *shader, publishedDiagnostic, stockShader });
                    if (variantsPublished) {
                        waterReflectionReplacementAccepted.fetch_add(
                            1,
                            std::memory_order_relaxed);
                        (void)shaderCatalog.registerShader(
                            stockShader,
                            diagnostics::ShaderStage::pixel,
                            bytecode,
                            bytecodeLength);
                        if (diagnosticShader) {
                            (void)shaderCatalog.registerShader(
                                diagnosticShader,
                                diagnostics::ShaderStage::pixel,
                                waterSelection.diagnosticData,
                                waterSelection.diagnosticSize);
                        }
                    } else {
                        waterReflectionStockFallbacks.fetch_add(
                            1,
                            std::memory_order_relaxed);
                        (*shader)->Release();
                        *shader = nullptr;
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreatePixelShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                    if (stockShader) {
                        stockShader->Release();
                    }
                    if (diagnosticShader) {
                        diagnosticShader->Release();
                    }
                } else {
                    waterReflectionStockFallbacks.fetch_add(
                        1,
                        std::memory_order_relaxed);
                    if (waterSelection.replaced()) {
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreatePixelShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                }
                if (SUCCEEDED(result) && shader && *shader) {
                    (void)shaderCatalog.registerShader(
                        *shader,
                        diagnostics::ShaderStage::pixel,
                        selectedBytecode,
                        selectedBytecodeLength);
                }
                return result;
            }

            const auto result = originalCreatePixelShader(
                device,
                bytecode,
                bytecodeLength,
                linkage,
                shader);
            if (SUCCEEDED(result) && shader && *shader) {
                (void)shaderCatalog.registerShader(
                    *shader,
                    diagnostics::ShaderStage::pixel,
                    bytecode,
                    bytecodeLength);
            }
            return result;
        }

        HRESULT STDMETHODCALLTYPE hookCreateComputeShader(
            ID3D11Device* device,
            const void* bytecode,
            SIZE_T bytecodeLength,
            ID3D11ClassLinkage* linkage,
            ID3D11ComputeShader** shader) noexcept
        {
            if (!originalCreateComputeShader) {
                return E_UNEXPECTED;
            }
            const auto selection = fixes::selectSaoComputeShader(
                bytecode,
                bytecodeLength);
            const auto hbaoSelection = fixes::selectHbaoComputeShader(
                bytecode,
                bytecodeLength);
            const auto replacementCounters =
                saoReplacementCounters(selection.replacement);
            if (replacementCounters.attempts) {
                replacementCounters.attempts->fetch_add(
                    1, std::memory_order_relaxed);
            }
            auto selectedBytecode = selection.data;
            auto selectedBytecodeLength = selection.size;
            auto result = originalCreateComputeShader(
                device,
                selectedBytecode,
                selectedBytecodeLength,
                linkage,
                shader);
            if (selection.replaced()) {
                if (SUCCEEDED(result) && shader && *shader) {
                    ID3D11ComputeShader* hbaoShader{};
                    ID3D11ComputeShader* stockShader{};
                    const auto hbaoResult = hbaoSelection.replaced() ?
                        originalCreateComputeShader(
                            device,
                            hbaoSelection.data,
                            hbaoSelection.size,
                            linkage,
                            &hbaoShader) : E_FAIL;
                    const auto hbaoReady =
                        SUCCEEDED(hbaoResult) && hbaoShader;
                    if (!hbaoReady) {
                        hbaoShader = *shader;
                        hbaoShader->AddRef();
                        if (!hbaoShaderFallbackReported.exchange(
                                true,
                                std::memory_order_acq_rel)) {
                            logging::critical(
                                "HBAO compute shader creation failed; the HBAO hot mode will use corrected SAO for this runtime.");
                        }
                    }
                    const auto stockResult = originalCreateComputeShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        &stockShader);
                    const auto variantsPublished =
                        SUCCEEDED(stockResult) && stockShader &&
                        saoComputeVariants.publish(
                            *shader,
                            { *shader, hbaoShader, stockShader });
                    if (variantsPublished) {
                        if (selection.replacement ==
                            fixes::SaoShaderReplacement::rawAo) {
                            (void)saoRawAoOwners.publish(
                                *shader,
                                { *shader });
                        }
                        replacementCounters.accepted->fetch_add(
                            1, std::memory_order_relaxed);
                        (void)shaderCatalog.registerShader(
                            stockShader,
                            diagnostics::ShaderStage::compute,
                            bytecode,
                            bytecodeLength);
                        if (hbaoReady) {
                            (void)shaderCatalog.registerShader(
                                hbaoShader,
                                diagnostics::ShaderStage::compute,
                                hbaoSelection.data,
                                hbaoSelection.size);
                        }
                    } else {
                        replacementCounters.fallbacks->fetch_add(
                            1, std::memory_order_relaxed);
                        (*shader)->Release();
                        *shader = nullptr;
                        selectedBytecode = bytecode;
                        selectedBytecodeLength = bytecodeLength;
                        result = originalCreateComputeShader(
                            device,
                            bytecode,
                            bytecodeLength,
                            linkage,
                            shader);
                    }
                    if (stockShader) {
                        stockShader->Release();
                    }
                    if (hbaoShader) {
                        hbaoShader->Release();
                    }
                } else {
                    replacementCounters.fallbacks->fetch_add(
                        1, std::memory_order_relaxed);
                    selectedBytecode = bytecode;
                    selectedBytecodeLength = bytecodeLength;
                    result = originalCreateComputeShader(
                        device,
                        bytecode,
                        bytecodeLength,
                        linkage,
                        shader);
                }
            }
            if (SUCCEEDED(result) && shader && *shader) {
                (void)shaderCatalog.registerShader(
                    *shader,
                    diagnostics::ShaderStage::compute,
                    selectedBytecode,
                    selectedBytecodeLength);
            }
            return result;
        }

        void STDMETHODCALLTYPE hookVSSetShader(
            ID3D11DeviceContext* context,
            ID3D11VertexShader* shader,
            ID3D11ClassInstance* const* instances,
            UINT count) noexcept
        {
            const auto variant = runtime::sslrFullFixEnabled() ?
                SslrVariant::fixed : SslrVariant::stock;
            auto* const selected = sslrVertexVariants.select(
                shader,
                static_cast<std::size_t>(variant));
            if (auto* record = shaderCatalog.find(selected)) {
                record->binds.fetch_add(1, std::memory_order_relaxed);
            }
            if (originalVSSetShader) {
                originalVSSetShader(context, selected, instances, count);
            }
        }

        void STDMETHODCALLTYPE hookPSSetShader(
            ID3D11DeviceContext* context,
            ID3D11PixelShader* shader,
            ID3D11ClassInstance* const* instances,
            UINT count) noexcept
        {
            const auto fullFix = runtime::sslrFullFixEnabled();
            auto* selected = sslrPixelVariants.select(
                shader,
                static_cast<std::size_t>(fullFix ?
                    SslrVariant::fixed : SslrVariant::stock));
            const auto cubemapFix = runtime::cubemapStereoFixEnabled();
            auto compositeVariant = CompositeVariant::stock;
            switch (runtime::reflectionWorldMode()) {
            case runtime::ReflectionWorldMode::corrected:
                if (cubemapFix) {
                    compositeVariant = CompositeVariant::corrected;
                }
                break;
            case runtime::ReflectionWorldMode::rawSslr:
                compositeVariant = CompositeVariant::rawSslr;
                break;
            case runtime::ReflectionWorldMode::rawCubemap:
                compositeVariant = cubemapFix ?
                    CompositeVariant::rawCubemap :
                    CompositeVariant::rawStockCubemap;
                break;
            }
            selected = reflectionCompositeVariants.select(
                selected,
                static_cast<std::size_t>(compositeVariant));
            const auto waterVariant =
                !runtime::waterReflectionStereoFixEnabled() ?
                    WaterReflectionVariant::stock :
                    (runtime::waterReflectionRayDiagnosticEnabled() ?
                        WaterReflectionVariant::rayDirection :
                        WaterReflectionVariant::corrected);
            selected = closeWaterReflectionVariants.select(
                selected,
                static_cast<std::size_t>(waterVariant));
            const auto farWaterVariant =
                runtime::farWaterReflectionStereoFixEnabled() ?
                    WaterReflectionVariant::corrected :
                    WaterReflectionVariant::stock;
            activeCorrectedFarWater =
                farWaterReflectionVariants.contains(shader) &&
                farWaterVariant == WaterReflectionVariant::corrected;
            selected = farWaterReflectionVariants.select(
                selected,
                static_cast<std::size_t>(farWaterVariant));
            activePixelShader = shaderCatalog.find(selected);
            if (activePixelShader) {
                classifyPixelShaderBinding(*activePixelShader);
                activePixelShader->binds.fetch_add(1, std::memory_order_relaxed);
            }
            if (originalPSSetShader) {
                originalPSSetShader(context, selected, instances, count);
            }
            if (activeSslrRaytracePixel()) {
                fixes::observeGtaoCameraBinding(context);
            }
        }

        void STDMETHODCALLTYPE hookCSSetShader(
            ID3D11DeviceContext* context,
            ID3D11ComputeShader* shader,
            ID3D11ClassInstance* const* instances,
            UINT count) noexcept
        {
            const auto rawAoOwner = saoRawAoOwners.contains(shader);
            const auto mode = runtime::saoMode();
            activeStandaloneGtao = rawAoOwner &&
                mode == config::SaoMode::gtao;
            auto variant = SaoVariant::correctedSao;
            switch (mode) {
            case config::SaoMode::vanilla:
                variant = SaoVariant::stock;
                break;
            case config::SaoMode::hbao:
                variant = SaoVariant::hbao;
                break;
            case config::SaoMode::corrected:
            case config::SaoMode::gtao:
                variant = SaoVariant::correctedSao;
                break;
            }
            auto* const selected = saoComputeVariants.select(
                shader,
                static_cast<std::size_t>(variant));
            activeComputeShader = shaderCatalog.find(selected);
            if (activeComputeShader) {
                activeComputeShader->binds.fetch_add(1, std::memory_order_relaxed);
            }
            if (originalCSSetShader) {
                originalCSSetShader(context, selected, instances, count);
            }
        }

        void STDMETHODCALLTYPE hookDrawIndexed(
            ID3D11DeviceContext* context,
            UINT indexCount,
            UINT startIndex,
            INT baseVertex) noexcept
        {
            diagnostics::observeFocusShadowDepthDraw();
            diagnostics::observeShadowDraw(
                diagnostics::ShadowDrawKind::indexed,
                indexCount,
                1);
            fixes::ScopedFocusShadowMapBinding focusMapBinding(
                context,
                activeStockFocusShadowPixel() &&
                    runtime::focusShadowResourceFixEnabled());
            fixes::ScopedSslrWorldRadianceDraw worldRadiance(
                context,
                activeSslrRaytracePixel());
            fixes::ScopedFarWaterReflectionResources waterResources(
                context,
                activeCorrectedFarWater);
            recordPixelExecution(
                context,
                diagnostics::FocusShadowDrawCall{
                    .form = diagnostics::FocusShadowDrawForm::drawIndexed,
                    .elementCount = indexCount,
                    .instanceCount = 1,
                    .startElement = startIndex,
                    .baseVertex = baseVertex,
                });
            if (originalDrawIndexed) {
                originalDrawIndexed(context, indexCount, startIndex, baseVertex);
            }
            worldRadiance.finish();
        }

        void STDMETHODCALLTYPE hookDraw(
            ID3D11DeviceContext* context,
            UINT vertexCount,
            UINT startVertex) noexcept
        {
            diagnostics::observeFocusShadowDepthDraw();
            diagnostics::observeShadowDraw(
                diagnostics::ShadowDrawKind::vertices,
                vertexCount,
                1);
            fixes::ScopedFocusShadowMapBinding focusMapBinding(
                context,
                activeStockFocusShadowPixel() &&
                    runtime::focusShadowResourceFixEnabled());
            fixes::ScopedSslrWorldRadianceDraw worldRadiance(
                context,
                activeSslrRaytracePixel());
            fixes::ScopedFarWaterReflectionResources waterResources(
                context,
                activeCorrectedFarWater);
            recordPixelExecution(
                context,
                diagnostics::FocusShadowDrawCall{
                    .form = diagnostics::FocusShadowDrawForm::draw,
                    .elementCount = vertexCount,
                    .instanceCount = 1,
                    .startElement = startVertex,
                });
            if (originalDraw) {
                originalDraw(context, vertexCount, startVertex);
            }
            worldRadiance.finish();
        }

        void STDMETHODCALLTYPE hookDrawIndexedInstanced(
            ID3D11DeviceContext* context,
            UINT indexCount,
            UINT instanceCount,
            UINT startIndex,
            INT baseVertex,
            UINT startInstance) noexcept
        {
            diagnostics::observeFocusShadowDepthDraw();
            diagnostics::observeShadowDraw(
                diagnostics::ShadowDrawKind::indexedInstanced,
                indexCount,
                instanceCount);
            fixes::ScopedFocusShadowMapBinding focusMapBinding(
                context,
                activeStockFocusShadowPixel() &&
                    runtime::focusShadowResourceFixEnabled());
            fixes::ScopedSslrWorldRadianceDraw worldRadiance(
                context,
                activeSslrRaytracePixel());
            fixes::ScopedFarWaterReflectionResources waterResources(
                context,
                activeCorrectedFarWater);
            recordPixelExecution(
                context,
                diagnostics::FocusShadowDrawCall{
                    .form = diagnostics::FocusShadowDrawForm::
                        drawIndexedInstanced,
                    .elementCount = indexCount,
                    .instanceCount = instanceCount,
                    .startElement = startIndex,
                    .baseVertex = baseVertex,
                    .startInstance = startInstance,
                });
            if (originalDrawIndexedInstanced) {
                originalDrawIndexedInstanced(
                    context,
                    indexCount,
                    instanceCount,
                    startIndex,
                    baseVertex,
                    startInstance);
            }
            worldRadiance.finish();
        }

        void STDMETHODCALLTYPE hookDrawInstanced(
            ID3D11DeviceContext* context,
            UINT vertexCount,
            UINT instanceCount,
            UINT startVertex,
            UINT startInstance) noexcept
        {
            diagnostics::observeFocusShadowDepthDraw();
            diagnostics::observeShadowDraw(
                diagnostics::ShadowDrawKind::instanced,
                vertexCount,
                instanceCount);
            fixes::ScopedFocusShadowMapBinding focusMapBinding(
                context,
                activeStockFocusShadowPixel() &&
                    runtime::focusShadowResourceFixEnabled());
            fixes::ScopedSslrWorldRadianceDraw worldRadiance(
                context,
                activeSslrRaytracePixel());
            fixes::ScopedFarWaterReflectionResources waterResources(
                context,
                activeCorrectedFarWater);
            recordPixelExecution(
                context,
                diagnostics::FocusShadowDrawCall{
                    .form = diagnostics::FocusShadowDrawForm::drawInstanced,
                    .elementCount = vertexCount,
                    .instanceCount = instanceCount,
                    .startElement = startVertex,
                    .startInstance = startInstance,
                });
            if (originalDrawInstanced) {
                originalDrawInstanced(
                    context,
                    vertexCount,
                    instanceCount,
                    startVertex,
                    startInstance);
            }
            worldRadiance.finish();
        }

        void STDMETHODCALLTYPE hookDispatch(
            ID3D11DeviceContext* context,
            UINT x,
            UINT y,
            UINT z) noexcept
        {
            if (executingPrivateGtao) {
                if (originalDispatch) {
                    originalDispatch(context, x, y, z);
                }
                return;
            }
            recordComputeExecution(context, x, y, z);
            if (activeStandaloneGtao) {
                executingPrivateGtao = true;
                const auto replaced = fixes::executeStandaloneGtao(
                    context, x, y, z);
                executingPrivateGtao = false;
                if (replaced) {
                    return;
                }
            }
            if (originalDispatch) {
                originalDispatch(context, x, y, z);
            }
        }

        HRESULT STDMETHODCALLTYPE hookMap(
            ID3D11DeviceContext* context,
            ID3D11Resource* resource,
            UINT subresource,
            D3D11_MAP mapType,
            UINT mapFlags,
            D3D11_MAPPED_SUBRESOURCE* mapped) noexcept
        {
            if (!originalMap) {
                return E_UNEXPECTED;
            }
            const auto result = originalMap(
                context,
                resource,
                subresource,
                mapType,
                mapFlags,
                mapped);
            if (SUCCEEDED(result) && mapped) {
                fixes::observeGtaoMap(
                    resource,
                    subresource,
                    mapType,
                    *mapped);
            }
            return result;
        }

        void STDMETHODCALLTYPE hookUnmap(
            ID3D11DeviceContext* context,
            ID3D11Resource* resource,
            UINT subresource) noexcept
        {
            fixes::observeGtaoUnmap(resource, subresource);
            if (originalUnmap) {
                originalUnmap(context, resource, subresource);
            }
        }

        void STDMETHODCALLTYPE hookOMSetRenderTargets(
            ID3D11DeviceContext* context,
            UINT renderTargetViewCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthTarget) noexcept
        {
            diagnostics::observeFocusShadowRenderTargets(
                renderTargetViewCount,
                renderTargetViews,
                depthTarget);
            if (originalOMSetRenderTargets) {
                originalOMSetRenderTargets(
                    context,
                    renderTargetViewCount,
                    renderTargetViews,
                    depthTarget);
            }
        }

        void STDMETHODCALLTYPE hookOMSetRenderTargetsAndUnorderedAccessViews(
            ID3D11DeviceContext* context,
            UINT renderTargetViewCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthTarget,
            UINT unorderedAccessViewStartSlot,
            UINT unorderedAccessViewCount,
            ID3D11UnorderedAccessView* const* unorderedAccessViews,
            const UINT* initialCounts) noexcept
        {
            diagnostics::observeFocusShadowRenderTargets(
                renderTargetViewCount,
                renderTargetViews,
                depthTarget);
            if (originalOMSetRenderTargetsAndUnorderedAccessViews) {
                originalOMSetRenderTargetsAndUnorderedAccessViews(
                    context,
                    renderTargetViewCount,
                    renderTargetViews,
                    depthTarget,
                    unorderedAccessViewStartSlot,
                    unorderedAccessViewCount,
                    unorderedAccessViews,
                    initialCounts);
            }
        }

        [[nodiscard]] const char* minHookStatusName(MH_STATUS status) noexcept
        {
            const auto* text = MH_StatusToString(status);
            return text ? text : "MH_UNKNOWN_STATUS";
        }

        void rollbackDetours(std::array<MethodDetour, 15>& detours) noexcept
        {
            methodHooksInstalled.store(false, std::memory_order_release);
            for (auto& detour : detours) {
                if (!detour.created) {
                    continue;
                }
                (void)MH_DisableHook(detour.target);
                (void)MH_RemoveHook(detour.target);
                detour.created = false;
            }
            (void)MH_Uninitialize();
            originalCreateVertexShader = nullptr;
            originalCreatePixelShader = nullptr;
            originalCreateComputeShader = nullptr;
            originalPSSetShader = nullptr;
            originalVSSetShader = nullptr;
            originalCSSetShader = nullptr;
            originalDrawIndexed = nullptr;
            originalDraw = nullptr;
            originalDrawIndexedInstanced = nullptr;
            originalDrawInstanced = nullptr;
            originalDispatch = nullptr;
            originalMap = nullptr;
            originalUnmap = nullptr;
            originalOMSetRenderTargets = nullptr;
            originalOMSetRenderTargetsAndUnorderedAccessViews = nullptr;
        }

        [[nodiscard]] bool installMethodDetours(
            ID3D11Device* device,
            ID3D11DeviceContext* context) noexcept
        {
            auto** deviceVtable = *reinterpret_cast<void***>(device);
            auto** contextVtable = *reinterpret_cast<void***>(context);
            if (!isReadableRange(
                    deviceVtable,
                    (kCreateComputeShaderVtableIndex + 1) * sizeof(void*)) ||
                !isReadableRange(
                    contextVtable,
                    (kCSSetShaderVtableIndex + 1) * sizeof(void*))) {
                logging::critical(
                    "D3D11 method-table readable-range gate failed.");
                return false;
            }

            methodDetours = {
                MethodDetour{
                    "CreateVertexShader",
                    deviceVtable[kCreateVertexShaderVtableIndex],
                    reinterpret_cast<void*>(&hookCreateVertexShader) },
                MethodDetour{
                    "CreatePixelShader",
                    deviceVtable[kCreatePixelShaderVtableIndex],
                    reinterpret_cast<void*>(&hookCreatePixelShader) },
                MethodDetour{
                    "CreateComputeShader",
                    deviceVtable[kCreateComputeShaderVtableIndex],
                    reinterpret_cast<void*>(&hookCreateComputeShader) },
                MethodDetour{
                    "PSSetShader",
                    contextVtable[kPSSetShaderVtableIndex],
                    reinterpret_cast<void*>(&hookPSSetShader) },
                MethodDetour{
                    "VSSetShader",
                    contextVtable[kVSSetShaderVtableIndex],
                    reinterpret_cast<void*>(&hookVSSetShader) },
                MethodDetour{
                    "CSSetShader",
                    contextVtable[kCSSetShaderVtableIndex],
                    reinterpret_cast<void*>(&hookCSSetShader) },
                MethodDetour{
                    "DrawIndexed",
                    contextVtable[kDrawIndexedVtableIndex],
                    reinterpret_cast<void*>(&hookDrawIndexed) },
                MethodDetour{
                    "Draw",
                    contextVtable[kDrawVtableIndex],
                    reinterpret_cast<void*>(&hookDraw) },
                MethodDetour{
                    "DrawIndexedInstanced",
                    contextVtable[kDrawIndexedInstancedVtableIndex],
                    reinterpret_cast<void*>(&hookDrawIndexedInstanced) },
                MethodDetour{
                    "DrawInstanced",
                    contextVtable[kDrawInstancedVtableIndex],
                    reinterpret_cast<void*>(&hookDrawInstanced) },
                MethodDetour{
                    "Dispatch",
                    contextVtable[kDispatchVtableIndex],
                    reinterpret_cast<void*>(&hookDispatch) },
                MethodDetour{
                    "OMSetRenderTargets",
                    contextVtable[kOMSetRenderTargetsVtableIndex],
                    reinterpret_cast<void*>(&hookOMSetRenderTargets) },
                MethodDetour{
                    "OMSetRenderTargetsAndUnorderedAccessViews",
                    contextVtable[
                        kOMSetRenderTargetsAndUnorderedAccessViewsVtableIndex],
                    reinterpret_cast<void*>(
                        &hookOMSetRenderTargetsAndUnorderedAccessViews) },
                MethodDetour{
                    "Map",
                    contextVtable[kMapVtableIndex],
                    reinterpret_cast<void*>(&hookMap) },
                MethodDetour{
                    "Unmap",
                    contextVtable[kUnmapVtableIndex],
                    reinterpret_cast<void*>(&hookUnmap) },
            };

            auto& detours = methodDetours;
            const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
            for (const auto& detour : detours) {
                DetourPatchIdentity existingPatch{};
                if (!isExecutableAddress(detour.target) ||
                    !addressBelongsToModule(detour.target, d3d11) ||
                    captureMinHookPatchIdentity(
                        detour.target,
                        existingPatch)) {
                    logging::critical(
                        "Independent ownership gate rejected {} target={}; another renderer hook may already own it.",
                        detour.name,
                        detour.target);
                    return false;
                }
            }

            const auto initializeStatus = MH_Initialize();
            if (initializeStatus != MH_OK) {
                logging::critical(
                    "MinHook initialization failed: {} ({}).",
                    minHookStatusName(initializeStatus),
                    static_cast<int>(initializeStatus));
                return false;
            }
            for (auto& detour : detours) {
                void* trampoline = nullptr;
                const auto status = MH_CreateHook(
                    detour.target,
                    detour.hook,
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "{} detour creation/prologue gate failed: {} ({}), trampoline={}.",
                        detour.name,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    rollbackDetours(detours);
                    return false;
                }
                detour.trampoline = trampoline;
                detour.created = true;
            }
            originalCreateVertexShader =
                reinterpret_cast<CreateVertexShaderFunction>(
                    detours[0].trampoline);
            originalCreatePixelShader =
                reinterpret_cast<CreatePixelShaderFunction>(
                    detours[1].trampoline);
            originalCreateComputeShader =
                reinterpret_cast<CreateComputeShaderFunction>(
                    detours[2].trampoline);
            originalPSSetShader =
                reinterpret_cast<PSSetShaderFunction>(detours[3].trampoline);
            originalVSSetShader =
                reinterpret_cast<VSSetShaderFunction>(detours[4].trampoline);
            originalCSSetShader =
                reinterpret_cast<CSSetShaderFunction>(detours[5].trampoline);
            originalDrawIndexed =
                reinterpret_cast<DrawIndexedFunction>(detours[6].trampoline);
            originalDraw =
                reinterpret_cast<DrawFunction>(detours[7].trampoline);
            originalDrawIndexedInstanced =
                reinterpret_cast<DrawIndexedInstancedFunction>(
                    detours[8].trampoline);
            originalDrawInstanced =
                reinterpret_cast<DrawInstancedFunction>(
                    detours[9].trampoline);
            originalDispatch =
                reinterpret_cast<DispatchFunction>(detours[10].trampoline);
            originalOMSetRenderTargets =
                reinterpret_cast<OMSetRenderTargetsFunction>(
                    detours[11].trampoline);
            originalOMSetRenderTargetsAndUnorderedAccessViews =
                reinterpret_cast<
                    OMSetRenderTargetsAndUnorderedAccessViewsFunction>(
                    detours[12].trampoline);
            originalMap =
                reinterpret_cast<MapFunction>(detours[13].trampoline);
            originalUnmap =
                reinterpret_cast<UnmapFunction>(detours[14].trampoline);
            for (const auto& detour : detours) {
                const auto status = MH_QueueEnableHook(detour.target);
                if (status != MH_OK) {
                    logging::critical(
                        "{} detour queue failed: {} ({}).",
                        detour.name,
                        minHookStatusName(status),
                        static_cast<int>(status));
                    rollbackDetours(detours);
                    return false;
                }
            }
            const auto applyStatus = MH_ApplyQueued();
            if (applyStatus != MH_OK) {
                logging::critical(
                    "D3D11 detour activation failed: {} ({}).",
                    minHookStatusName(applyStatus),
                    static_cast<int>(applyStatus));
                rollbackDetours(detours);
                return false;
            }
            for (auto& detour : detours) {
                if (!captureMinHookPatchIdentity(detour.target, detour.patch)) {
                    logging::critical(
                        "{} activated but ownership could not be proven.",
                        detour.name);
                    rollbackDetours(detours);
                    return false;
                }
            }
            if (diagnostics::installFocusShadowCaptureHooks()) {
                logging::info(
                    "Installed exact Fallout4VR focus-shadow producer and render-task ownership capture.");
            } else {
                logging::critical(
                    "Focus-shadow native identity/hook gate failed; GPU capture remains available but producer/task correlation is disabled.");
            }
            if (!diagnostics::installShadowPhase0ProfilerHooks()) {
                logging::critical(
                    "Shadow Phase 0 profiler identity/hook gate failed; profiling remains disabled.");
            }
            if (!fixes::installWorldFrustumFix()) {
                logging::critical(
                    "Main-world far-plane identity/hook gate failed; the camera projection remains stock.");
            }
            (void)fixes::initializeSslrWorldRadiance(device, context);
            methodHooksInstalled.store(true, std::memory_order_release);
            logging::info(
                "Installed and ownership-verified fifteen-method D3D11 boundary; standalone GTAO camera capture, stock/fixed SAO, SSLR, and reflection hot A/B paths are armed.");
            logging::info(
                "Reflection hot A/B follows GPFIX.ini: bEnableFullFix selects stock/fixed SSLR stages, Cubemaps.bEnableStereoFix selects stock/fixed cubemap direction, and the mutually exclusive raw-world flags select the diagnostic presentation.");
            return true;
        }

        HRESULT WINAPI hookCreateDeviceAndSwapChain(
            IDXGIAdapter* adapter,
            D3D_DRIVER_TYPE driverType,
            HMODULE software,
            UINT flags,
            const D3D_FEATURE_LEVEL* levels,
            UINT levelCount,
            UINT sdkVersion,
            const DXGI_SWAP_CHAIN_DESC* swapChainDescription,
            IDXGISwapChain** swapChain,
            ID3D11Device** device,
            D3D_FEATURE_LEVEL* selectedLevel,
            ID3D11DeviceContext** immediateContext) noexcept
        {
            deviceCreationCalls.fetch_add(1, std::memory_order_relaxed);
            if (!originalCreateDeviceAndSwapChain) {
                return E_UNEXPECTED;
            }
            const auto result = originalCreateDeviceAndSwapChain(
                adapter,
                driverType,
                software,
                flags,
                levels,
                levelCount,
                sdkVersion,
                swapChainDescription,
                swapChain,
                device,
                selectedLevel,
                immediateContext);
            if (FAILED(result) || !device || !*device ||
                !immediateContext || !*immediateContext) {
                return result;
            }
            auto expected = false;
            if (!deviceCaptured.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel)) {
                return result;
            }
            if (!installMethodDetours(*device, *immediateContext)) {
                logging::critical(
                    "D3D11 device captured but method ownership failed; GPFIX remains pass-through.");
                return result;
            }
            logging::info(
                "Fallout4VR D3D11 device captured; shader/resource census is active.");
            return result;
        }

        void appendResource(
            std::string& output,
            const diagnostics::ResourceDescription& resource)
        {
            if (!resource.present) {
                return;
            }
            fmt::format_to(
                std::back_inserter(output),
                "{}:vf{}/rf{} {}x{} a{} s{} vd{};",
                resource.slot,
                resource.viewFormat,
                resource.resourceFormat,
                resource.width,
                resource.height,
                resource.arraySize,
                resource.sampleCount,
                resource.viewDimension);
        }

        [[nodiscard]] const char* shaderStageName(
            const diagnostics::ShaderStage stage) noexcept
        {
            switch (stage) {
            case diagnostics::ShaderStage::vertex:
                return "VS";
            case diagnostics::ShaderStage::pixel:
                return "PS";
            case diagnostics::ShaderStage::compute:
                return "CS";
            default:
                return "unknown";
            }
        }

        [[nodiscard]] const char* focusShadowDrawFormName(
            const diagnostics::FocusShadowDrawForm form) noexcept
        {
            switch (form) {
            case diagnostics::FocusShadowDrawForm::draw:
                return "Draw";
            case diagnostics::FocusShadowDrawForm::drawIndexed:
                return "DrawIndexed";
            case diagnostics::FocusShadowDrawForm::drawInstanced:
                return "DrawInstanced";
            case diagnostics::FocusShadowDrawForm::drawIndexedInstanced:
                return "DrawIndexedInstanced";
            default:
                return "unknown";
            }
        }

        void reportRecord(const diagnostics::ShaderRecord& record)
        {
            std::string resources;
            resources.reserve(1024);
            for (const auto& resource : record.contract.shaderResources) {
                appendResource(resources, resource);
            }
            std::string unorderedAccess;
            unorderedAccess.reserve(512);
            for (const auto& resource :
                 record.contract.unorderedAccessResources) {
                appendResource(unorderedAccess, resource);
            }
            const auto& checksum = record.identity.dxbcChecksum;
            const auto& color = record.contract.colorTarget;
            const auto& depth = record.contract.depthTarget;
            const auto semantic = record.semantic.load(
                std::memory_order_acquire);
            logging::info(
                "SHADER stage={} semantic={} hash={:016X} bytes={} dxbc={} checksum={:08X}{:08X}{:08X}{:08X} binds={} executions={} viewport=({:.1f},{:.1f} {:.1f}x{:.1f} count={} sideBySide={}) dispatch={}x{}x{} color=vf{}/rf{} {}x{} a{} s{} depth=vf{}/rf{} {}x{} a{} s{} srvs=[{}] uavs=[{}]",
                shaderStageName(record.stage),
                shaderSemanticName(semantic),
                record.identity.hash,
                record.identity.bytecodeSize,
                record.identity.hasDxbcHeader,
                checksum[0],
                checksum[1],
                checksum[2],
                checksum[3],
                record.binds.load(std::memory_order_relaxed),
                record.executions.load(std::memory_order_relaxed),
                record.contract.viewportX,
                record.contract.viewportY,
                record.contract.viewportWidth,
                record.contract.viewportHeight,
                record.contract.viewportCount,
                record.contract.sideBySideViewport,
                record.contract.dispatchX,
                record.contract.dispatchY,
                record.contract.dispatchZ,
                color.viewFormat,
                color.resourceFormat,
                color.width,
                color.height,
                color.arraySize,
                color.sampleCount,
                depth.viewFormat,
                depth.resourceFormat,
                depth.width,
                depth.height,
                depth.arraySize,
                depth.sampleCount,
                resources,
                unorderedAccess);
        }

        void reporterMain() noexcept
        {
            // F4SE plugins are process-lifetime modules. This bounded reporter
            // is deliberately retained until ExitProcess and performs all file
            // logging outside D3D callbacks.
            auto previousShadowProfile =
                diagnostics::shadowPhase0Snapshot();
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(5));
                try {
                    const auto shadowProfile =
                        diagnostics::shadowPhase0Snapshot();
                    if (shadowProfile.level != 0) {
                        const auto delta = [](const std::uint64_t current,
                                              const std::uint64_t previous) {
                            return current >= previous ?
                                current - previous : 0;
                        };
                        logging::info(
                            "Shadow Phase 0 / 5s: hooks={}, level={}, frames={} cpuTicks={}, casters={} cpuTicks={}, passes={}, queues={}, tasks={} cpuTicks={}, draws=[indexed={},vertices={},indexedInstanced={},instanced={}] elements={}, instances={}, attributionOverflows={}, droppedThreads={}.",
                            shadowProfile.hooksInstalled,
                            shadowProfile.level,
                            delta(
                                shadowProfile.frameCalls,
                                previousShadowProfile.frameCalls),
                            delta(
                                shadowProfile.frameTicks,
                                previousShadowProfile.frameTicks),
                            delta(
                                shadowProfile.collectorCalls,
                                previousShadowProfile.collectorCalls),
                            delta(
                                shadowProfile.collectorTicks,
                                previousShadowProfile.collectorTicks),
                            delta(
                                shadowProfile.passRecords,
                                previousShadowProfile.passRecords),
                            delta(
                                shadowProfile.queueCalls,
                                previousShadowProfile.queueCalls),
                            delta(
                                shadowProfile.taskExecutions,
                                previousShadowProfile.taskExecutions),
                            delta(
                                shadowProfile.taskTicks,
                                previousShadowProfile.taskTicks),
                            delta(
                                shadowProfile.drawIndexedCalls,
                                previousShadowProfile.drawIndexedCalls),
                            delta(
                                shadowProfile.drawCalls,
                                previousShadowProfile.drawCalls),
                            delta(
                                shadowProfile.drawIndexedInstancedCalls,
                                previousShadowProfile.drawIndexedInstancedCalls),
                            delta(
                                shadowProfile.drawInstancedCalls,
                                previousShadowProfile.drawInstancedCalls),
                            delta(
                                shadowProfile.drawElements,
                                previousShadowProfile.drawElements),
                            delta(
                                shadowProfile.drawInstances,
                                previousShadowProfile.drawInstances),
                            delta(
                                shadowProfile.attributionOverflows,
                                previousShadowProfile.attributionOverflows),
                            delta(
                                shadowProfile.droppedThreads,
                                previousShadowProfile.droppedThreads));
                        logging::info(
                            "Shadow Phase 0 stages / 5s: hooks={}, traversal={} cpuTicks={}, serialCapture={} cpuTicks={}, dispatch={} cpuTicks={}, workers={} cpuTicks={}, merge={} cpuTicks={}, dynamic=[kickoffs={},workers={} cpuTicks={},joins={},latencyTicks={},joinTicks={}].",
                            shadowProfile.stageHooksInstalled,
                            delta(
                                shadowProfile.traversalCalls,
                                previousShadowProfile.traversalCalls),
                            delta(
                                shadowProfile.traversalTicks,
                                previousShadowProfile.traversalTicks),
                            delta(
                                shadowProfile.serialCaptureCalls,
                                previousShadowProfile.serialCaptureCalls),
                            delta(
                                shadowProfile.serialCaptureTicks,
                                previousShadowProfile.serialCaptureTicks),
                            delta(
                                shadowProfile.dispatchCalls,
                                previousShadowProfile.dispatchCalls),
                            delta(
                                shadowProfile.dispatchTicks,
                                previousShadowProfile.dispatchTicks),
                            delta(
                                shadowProfile.workerCalls,
                                previousShadowProfile.workerCalls),
                            delta(
                                shadowProfile.workerTicks,
                                previousShadowProfile.workerTicks),
                            delta(
                                shadowProfile.mergeCalls,
                                previousShadowProfile.mergeCalls),
                            delta(
                                shadowProfile.mergeTicks,
                                previousShadowProfile.mergeTicks),
                            delta(
                                shadowProfile.dynamicKickoffs,
                                previousShadowProfile.dynamicKickoffs),
                            delta(
                                shadowProfile.dynamicWorkerCalls,
                                previousShadowProfile.dynamicWorkerCalls),
                            delta(
                                shadowProfile.dynamicWorkerTicks,
                                previousShadowProfile.dynamicWorkerTicks),
                            delta(
                                shadowProfile.dynamicJoins,
                                previousShadowProfile.dynamicJoins),
                            delta(
                                shadowProfile.dynamicLatencyTicks,
                                previousShadowProfile.dynamicLatencyTicks),
                            delta(
                                shadowProfile.dynamicJoinTicks,
                                previousShadowProfile.dynamicJoinTicks));
                        logging::info(
                            "Dynamic shadow worker lanes / 5s: lane0=[calls={},ticks={}], lane1=[calls={},ticks={}], lane2=[calls={},ticks={}], lane3=[calls={},ticks={}].",
                            delta(
                                shadowProfile.dynamicWorkerLaneCalls[0],
                                previousShadowProfile
                                    .dynamicWorkerLaneCalls[0]),
                            delta(
                                shadowProfile.dynamicWorkerLaneTicks[0],
                                previousShadowProfile
                                    .dynamicWorkerLaneTicks[0]),
                            delta(
                                shadowProfile.dynamicWorkerLaneCalls[1],
                                previousShadowProfile
                                    .dynamicWorkerLaneCalls[1]),
                            delta(
                                shadowProfile.dynamicWorkerLaneTicks[1],
                                previousShadowProfile
                                    .dynamicWorkerLaneTicks[1]),
                            delta(
                                shadowProfile.dynamicWorkerLaneCalls[2],
                                previousShadowProfile
                                    .dynamicWorkerLaneCalls[2]),
                            delta(
                                shadowProfile.dynamicWorkerLaneTicks[2],
                                previousShadowProfile
                                    .dynamicWorkerLaneTicks[2]),
                            delta(
                                shadowProfile.dynamicWorkerLaneCalls[3],
                                previousShadowProfile
                                    .dynamicWorkerLaneCalls[3]),
                            delta(
                                shadowProfile.dynamicWorkerLaneTicks[3],
                                previousShadowProfile
                                    .dynamicWorkerLaneTicks[3]));
                        constexpr std::array traversalBinNames{
                            "0",
                            "1-15",
                            "16-31",
                            "32-63",
                            "64-127",
                            "128-255",
                            "256-511",
                            "512-1023",
                            "1024+",
                        };
                        std::string traversalHistogram;
                        for (std::size_t index = 0;
                             index < traversalBinNames.size();
                             ++index) {
                            if (!traversalHistogram.empty()) {
                                traversalHistogram += ',';
                            }
                            traversalHistogram += fmt::format(
                                "{}:[calls={},casters={},passes={},ticks={}]",
                                traversalBinNames[index],
                                delta(
                                    shadowProfile.traversalBinCalls[index],
                                    previousShadowProfile
                                        .traversalBinCalls[index]),
                                delta(
                                    shadowProfile
                                        .traversalBinCollectors[index],
                                    previousShadowProfile
                                        .traversalBinCollectors[index]),
                                delta(
                                    shadowProfile.traversalBinPasses[index],
                                    previousShadowProfile
                                        .traversalBinPasses[index]),
                                delta(
                                    shadowProfile.traversalBinTicks[index],
                                    previousShadowProfile
                                        .traversalBinTicks[index]));
                        }
                        logging::info(
                            "Shadow traversal census / 5s: bins={{{}}}, families=[directional:calls{}/casters{}/passes{}/ticks{},frustumFocus:calls{}/casters{}/passes{}/ticks{},parabolic:calls{}/casters{}/passes{}/ticks{}], maximum=[casters={},passes={},ticks={}].",
                            traversalHistogram,
                            delta(
                                shadowProfile.traversalFamilyCalls[0],
                                previousShadowProfile.traversalFamilyCalls[0]),
                            delta(
                                shadowProfile.traversalFamilyCollectors[0],
                                previousShadowProfile
                                    .traversalFamilyCollectors[0]),
                            delta(
                                shadowProfile.traversalFamilyPasses[0],
                                previousShadowProfile
                                    .traversalFamilyPasses[0]),
                            delta(
                                shadowProfile.traversalFamilyTicks[0],
                                previousShadowProfile.traversalFamilyTicks[0]),
                            delta(
                                shadowProfile.traversalFamilyCalls[1],
                                previousShadowProfile.traversalFamilyCalls[1]),
                            delta(
                                shadowProfile.traversalFamilyCollectors[1],
                                previousShadowProfile
                                    .traversalFamilyCollectors[1]),
                            delta(
                                shadowProfile.traversalFamilyPasses[1],
                                previousShadowProfile
                                    .traversalFamilyPasses[1]),
                            delta(
                                shadowProfile.traversalFamilyTicks[1],
                                previousShadowProfile.traversalFamilyTicks[1]),
                            delta(
                                shadowProfile.traversalFamilyCalls[2],
                                previousShadowProfile.traversalFamilyCalls[2]),
                            delta(
                                shadowProfile.traversalFamilyCollectors[2],
                                previousShadowProfile
                                    .traversalFamilyCollectors[2]),
                            delta(
                                shadowProfile.traversalFamilyPasses[2],
                                previousShadowProfile
                                    .traversalFamilyPasses[2]),
                            delta(
                                shadowProfile.traversalFamilyTicks[2],
                                previousShadowProfile.traversalFamilyTicks[2]),
                            shadowProfile.maximumTraversalCollectors,
                            shadowProfile.maximumTraversalPasses,
                            shadowProfile.maximumTraversalTicks);
                        logging::info(
                            "Directional traversal overlap / 5s: pairFrames={}, matchedEntries={}, minimumEntries={}, exactSetFrames={}, exactOrderFrames={}, identityDrops={}, extraSamples={}, callsites=[D90D:calls{}/casters{}/passes{}/ticks{},D9CD:calls{}/casters{}/passes{}/ticks{},D9E2:calls{}/casters{}/passes{}/ticks{},DB92:calls{}/casters{}/passes{}/ticks{}].",
                            delta(
                                shadowProfile.directionalPairFrames,
                                previousShadowProfile.directionalPairFrames),
                            delta(
                                shadowProfile.directionalMatchedEntries,
                                previousShadowProfile
                                    .directionalMatchedEntries),
                            delta(
                                shadowProfile.directionalMinimumEntries,
                                previousShadowProfile
                                    .directionalMinimumEntries),
                            delta(
                                shadowProfile.directionalExactSetFrames,
                                previousShadowProfile
                                    .directionalExactSetFrames),
                            delta(
                                shadowProfile.directionalExactOrderFrames,
                                previousShadowProfile
                                    .directionalExactOrderFrames),
                            delta(
                                shadowProfile.directionalIdentityDrops,
                                previousShadowProfile
                                    .directionalIdentityDrops),
                            delta(
                                shadowProfile.directionalExtraSamples,
                                previousShadowProfile
                                    .directionalExtraSamples),
                            delta(
                                shadowProfile.directionalCallsiteCalls[0],
                                previousShadowProfile
                                    .directionalCallsiteCalls[0]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteCollectors[0],
                                previousShadowProfile
                                    .directionalCallsiteCollectors[0]),
                            delta(
                                shadowProfile.directionalCallsitePasses[0],
                                previousShadowProfile
                                    .directionalCallsitePasses[0]),
                            delta(
                                shadowProfile.directionalCallsiteTicks[0],
                                previousShadowProfile
                                    .directionalCallsiteTicks[0]),
                            delta(
                                shadowProfile.directionalCallsiteCalls[1],
                                previousShadowProfile
                                    .directionalCallsiteCalls[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteCollectors[1],
                                previousShadowProfile
                                    .directionalCallsiteCollectors[1]),
                            delta(
                                shadowProfile.directionalCallsitePasses[1],
                                previousShadowProfile
                                    .directionalCallsitePasses[1]),
                            delta(
                                shadowProfile.directionalCallsiteTicks[1],
                                previousShadowProfile
                                    .directionalCallsiteTicks[1]),
                            delta(
                                shadowProfile.directionalCallsiteCalls[2],
                                previousShadowProfile
                                    .directionalCallsiteCalls[2]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteCollectors[2],
                                previousShadowProfile
                                    .directionalCallsiteCollectors[2]),
                            delta(
                                shadowProfile.directionalCallsitePasses[2],
                                previousShadowProfile
                                    .directionalCallsitePasses[2]),
                            delta(
                                shadowProfile.directionalCallsiteTicks[2],
                                previousShadowProfile
                                    .directionalCallsiteTicks[2]),
                            delta(
                                shadowProfile.directionalCallsiteCalls[3],
                                previousShadowProfile
                                    .directionalCallsiteCalls[3]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteCollectors[3],
                                previousShadowProfile
                                    .directionalCallsiteCollectors[3]),
                            delta(
                                shadowProfile.directionalCallsitePasses[3],
                                previousShadowProfile
                                    .directionalCallsitePasses[3]),
                            delta(
                                shadowProfile.directionalCallsiteTicks[3],
                                previousShadowProfile
                                    .directionalCallsiteTicks[3]));
                        logging::info(
                            "Directional accumulator events / 5s: hooks={}, pairFrames={}, exactEventFrames={}, exactTokenSetFrames={}, exactObjectSetFrames={}, firstEvents={}, secondEvents={}, virtualEvents={}, preambleEvents={}, eventDrops={}.",
                            shadowProfile.eventHooksInstalled,
                            delta(
                                shadowProfile.directionalEventPairFrames,
                                previousShadowProfile
                                    .directionalEventPairFrames),
                            delta(
                                shadowProfile.directionalExactEventFrames,
                                previousShadowProfile
                                    .directionalExactEventFrames),
                            delta(
                                shadowProfile.directionalExactTokenSetFrames,
                                previousShadowProfile
                                    .directionalExactTokenSetFrames),
                            delta(
                                shadowProfile.directionalExactObjectSetFrames,
                                previousShadowProfile
                                    .directionalExactObjectSetFrames),
                            delta(
                                shadowProfile.directionalFirstEvents,
                                previousShadowProfile.directionalFirstEvents),
                            delta(
                                shadowProfile.directionalSecondEvents,
                                previousShadowProfile.directionalSecondEvents),
                            delta(
                                shadowProfile.directionalVirtualEvents,
                                previousShadowProfile
                                    .directionalVirtualEvents),
                            delta(
                                shadowProfile.directionalPreambleEvents,
                                previousShadowProfile
                                    .directionalPreambleEvents),
                            delta(
                                shadowProfile.directionalEventDrops,
                                previousShadowProfile.directionalEventDrops));
                        logging::info(
                            "Directional callback cost / 5s: D9CD=[virtualTicks={},preambleTicks={}], D9E2=[virtualTicks={},preambleTicks={}].",
                            delta(
                                shadowProfile
                                    .directionalCallsiteVirtualTicks[1],
                                previousShadowProfile
                                    .directionalCallsiteVirtualTicks[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsitePreambleTicks[1],
                                previousShadowProfile
                                    .directionalCallsitePreambleTicks[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteVirtualTicks[2],
                                previousShadowProfile
                                    .directionalCallsiteVirtualTicks[2]),
                            delta(
                                shadowProfile
                                    .directionalCallsitePreambleTicks[2],
                                previousShadowProfile
                                    .directionalCallsitePreambleTicks[2]));
                        logging::info(
                            "Directional callback results / 5s: D9CD=[virtual={},preamble={},accepted={},rejected={}], D9E2=[virtual={},preamble={},accepted={},rejected={}].",
                            delta(
                                shadowProfile
                                    .directionalCallsiteVirtualEvents[1],
                                previousShadowProfile
                                    .directionalCallsiteVirtualEvents[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsitePreambleEvents[1],
                                previousShadowProfile
                                    .directionalCallsitePreambleEvents[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteAcceptedEvents[1],
                                previousShadowProfile
                                    .directionalCallsiteAcceptedEvents[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteRejectedEvents[1],
                                previousShadowProfile
                                    .directionalCallsiteRejectedEvents[1]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteVirtualEvents[2],
                                previousShadowProfile
                                    .directionalCallsiteVirtualEvents[2]),
                            delta(
                                shadowProfile
                                    .directionalCallsitePreambleEvents[2],
                                previousShadowProfile
                                    .directionalCallsitePreambleEvents[2]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteAcceptedEvents[2],
                                previousShadowProfile
                                    .directionalCallsiteAcceptedEvents[2]),
                            delta(
                                shadowProfile
                                    .directionalCallsiteRejectedEvents[2],
                                previousShadowProfile
                                    .directionalCallsiteRejectedEvents[2]));
                        logging::info(
                            "Scoped directional accumulation / 5s: enabled={}, activations={}, restores={}, fallbacks={}.",
                            shadowProfile
                                .scopedDirectionalAccumulationEnabled,
                            delta(
                                shadowProfile.scopedDirectionalActivations,
                                previousShadowProfile
                                    .scopedDirectionalActivations),
                            delta(
                                shadowProfile.scopedDirectionalRestores,
                                previousShadowProfile
                                    .scopedDirectionalRestores),
                            delta(
                                shadowProfile.scopedDirectionalFallbacks,
                                previousShadowProfile
                                    .scopedDirectionalFallbacks));
                        logging::info(
                            "Directional shared-cascade replay / 5s: enabled={}, captures={}, replays={}, fallbacks={}, overflows={}.",
                            shadowProfile.sharedCascadeReplayEnabled,
                            delta(
                                shadowProfile.sharedCascadeCaptures,
                                previousShadowProfile.sharedCascadeCaptures),
                            delta(
                                shadowProfile.sharedCascadeReplays,
                                previousShadowProfile.sharedCascadeReplays),
                            delta(
                                shadowProfile.sharedCascadeFallbacks,
                                previousShadowProfile.sharedCascadeFallbacks),
                            delta(
                                shadowProfile.sharedCascadeOverflows,
                                previousShadowProfile.sharedCascadeOverflows));
                    }
                    previousShadowProfile = shadowProfile;
                    const auto focusCapture =
                        diagnostics::focusShadowCaptureSnapshot();
                    const auto focusResourceFix =
                        fixes::focusShadowResourceFixSnapshot();
                    auto focusReportExpected = false;
                    if ((focusCapture.complete || focusCapture.failed) &&
                        focusShadowCaptureReported.compare_exchange_strong(
                            focusReportExpected,
                            true,
                            std::memory_order_acq_rel)) {
                        logging::info(
                            "Focus-shadow temporal capture: copyIssued={}, complete={}, failed={}, valid={}, captureHooks={}, frames={}, attempts={}, pendingMaps={}, producerAttempts={}, producerCaptures={}, focusQueueCalls={}, tasksRegistered={}, tasksExecuted={}, mapPublishCalls={}, mapTasksExecuted={}, taskTargetPaths={}, droppedTasks={}, droppedTargetPaths={}, drawsWithoutTarget={}, result=0x{:08X}.",
                            focusCapture.copyIssued,
                            focusCapture.complete,
                            focusCapture.failed,
                            focusCapture.valid,
                            focusCapture.captureHooksInstalled,
                            focusCapture.frameCount,
                            focusCapture.attempts,
                            focusCapture.pendingMaps,
                            focusCapture.producerAttempts,
                            focusCapture.producerCaptures,
                            focusCapture.focusQueueCalls,
                            focusCapture.focusTasksRegistered,
                            focusCapture.focusTasksExecuted,
                            focusCapture.focusMapPublishCalls,
                            focusCapture.shadowMapTasksExecuted,
                            focusCapture.taskTargetPathCount,
                            focusCapture.droppedFocusTasks,
                            focusCapture.droppedTaskTargetPaths,
                            focusCapture.focusTaskDrawsWithoutTarget,
                            focusCapture.result);
                        logging::info(
                            "Focus-shadow resource correction: exactTargets={}, viewsCreated={}, createFailures={}, lockDrops={}, bindingAttempts={}, applied={}, alreadyCorrect={}, unavailable={}, restored={}, createResult=0x{:08X}, resource=0x{:X}.",
                            focusResourceFix.exactTargetsObserved,
                            focusResourceFix.viewsCreated,
                            focusResourceFix.createFailures,
                            focusResourceFix.lockDrops,
                            focusResourceFix.bindingAttempts,
                            focusResourceFix.bindingsApplied,
                            focusResourceFix.bindingsAlreadyCorrect,
                            focusResourceFix.bindingsUnavailable,
                            focusResourceFix.bindingsRestored,
                            focusResourceFix.lastCreateResult,
                            focusResourceFix.resourceIdentity);
                        for (std::size_t pathIndex = 0;
                             pathIndex < focusCapture.taskTargetPathCount;
                             ++pathIndex) {
                            const auto& path =
                                focusCapture.taskTargetPaths[pathIndex];
                            const auto kind =
                                path.kind == diagnostics::FocusShadowTaskKind::
                                                 descriptorBitSet ?
                                "bit8-set" :
                                path.kind == diagnostics::FocusShadowTaskKind::
                                                 descriptorBitClear ?
                                "bit8-clear" :
                                path.kind == diagnostics::FocusShadowTaskKind::
                                                 shadowMapMode1E ?
                                "shadow-map-mode-1e" :
                                "unknown";
                            const auto& depth = path.depthTarget;
                            logging::info(
                                "Focus-shadow exact-task target path {} kind={} flags=0x{:X} thread={} occurrences={} draws={} producers={}->{} taskOwners=0x{:X}->0x{:X} rtvCount={} dsv=[present={},resource={},vf{}/dim{},mip{},slice{}+{},rf{} {}x{} a{} samples={}].",
                                pathIndex,
                                kind,
                                path.descriptorFlags,
                                path.threadId,
                                path.occurrences,
                                path.drawCalls,
                                path.firstProducer,
                                path.lastProducer,
                                path.firstTaskOwner,
                                path.lastTaskOwner,
                                path.renderTargetViewCount,
                                depth.present,
                                depth.resourceOrdinal,
                                depth.viewFormat,
                                depth.viewDimension,
                                depth.mipSlice,
                                depth.firstArraySlice,
                                depth.viewArraySize,
                                depth.resourceFormat,
                                depth.width,
                                depth.height,
                                depth.resourceArraySize,
                                depth.sampleCount);
                            for (std::size_t targetIndex = 0;
                                 targetIndex < path.renderTargets.size();
                                 ++targetIndex) {
                                const auto& target =
                                    path.renderTargets[targetIndex];
                                if (!target.present) {
                                    continue;
                                }
                                logging::info(
                                    "Focus-shadow exact-task target path {} rtv{}=[resource={},vf{}/dim{},mip{},slice{}+{},rf{} {}x{} a{} samples={}].",
                                    pathIndex,
                                    targetIndex,
                                    target.resourceOrdinal,
                                    target.viewFormat,
                                    target.viewDimension,
                                    target.mipSlice,
                                    target.firstArraySlice,
                                    target.viewArraySize,
                                    target.resourceFormat,
                                    target.width,
                                    target.height,
                                    target.resourceArraySize,
                                    target.sampleCount);
                            }
                        }
                        if (focusCapture.complete) {
                            for (std::size_t frameIndex = 0;
                                 frameIndex < focusCapture.frameCount;
                                 ++frameIndex) {
                                const auto& frame =
                                    focusCapture.frames[frameIndex];
                                const auto& b2 = frame.dflight;
                                const auto& b12 = frame.camera;
                                const auto& sceneDepth = frame.sceneDepth;
                                const auto& shadowMap = frame.shadowMap;
                                const auto& alternateShadowMap =
                                    frame.alternateShadowMap;
                                const auto& depthTarget =
                                    frame.recentDepthTarget;
                                const auto& sceneDepthTarget =
                                    frame.sceneDepthTarget;
                                const auto& shadowDepthTarget =
                                    frame.shadowMapDepthTarget;
                                const auto& producer = frame.producer;
                                const auto& draw = frame.draw;
                                const auto& vertex = frame.vertexShader;
                                const auto& vertexChecksum =
                                    vertex.identity.dxbcChecksum;
                                logging::info(
                                    "Focus-shadow frame {} draw form={} elements={} instances={} startElement={} baseVertex={} startInstance={} vertex=[present={},bytes={},hash=0x{:016X},dxbc={},checksum={:08X}{:08X}{:08X}{:08X}].",
                                    frameIndex,
                                    focusShadowDrawFormName(draw.form),
                                    draw.elementCount,
                                    draw.instanceCount,
                                    draw.startElement,
                                    draw.baseVertex,
                                    draw.startInstance,
                                    vertex.present,
                                    vertex.identity.bytecodeSize,
                                    vertex.identity.hash,
                                    vertex.identity.hasDxbcHeader,
                                    vertexChecksum[0],
                                    vertexChecksum[1],
                                    vertexChecksum[2],
                                    vertexChecksum[3]);
                                logging::info(
                                    "Focus-shadow frame {} execution={} layer={} t5=[srv={},resource={},present={},vf{}/dim{},mip{}+{},slice{}+{},rf{} {}x{} a{}] t4=[srv={},resource={},present={},vf{}/dim{},slice{}+{}].",
                                    frameIndex,
                                    frame.executionOrdinal,
                                    b2[11][1],
                                    shadowMap.ordinal,
                                    shadowMap.resourceOrdinal,
                                    shadowMap.present,
                                    shadowMap.viewFormat,
                                    shadowMap.viewDimension,
                                    shadowMap.mostDetailedMip,
                                    shadowMap.mipLevels,
                                    shadowMap.firstArraySlice,
                                    shadowMap.viewArraySize,
                                    shadowMap.resourceFormat,
                                    shadowMap.width,
                                    shadowMap.height,
                                    shadowMap.resourceArraySize,
                                    alternateShadowMap.ordinal,
                                    alternateShadowMap.resourceOrdinal,
                                    alternateShadowMap.present,
                                    alternateShadowMap.viewFormat,
                                    alternateShadowMap.viewDimension,
                                    alternateShadowMap.firstArraySlice,
                                    alternateShadowMap.viewArraySize);
                                const auto sceneDepthAge =
                                    depthTarget.sequence >=
                                            sceneDepthTarget.sequence ?
                                    depthTarget.sequence -
                                        sceneDepthTarget.sequence :
                                    0;
                                logging::info(
                                    "Focus-shadow frame {} t3=[srv={},resource={},present={},vf{}/dim{},mip{}+{},rf{} {}x{} a{}] target=[sequence={},age={},resource={},present={},binds={},draws={},lastDraw={},vf{}/dim{},mip{}] matches={}; stereo=[{},{},{},{}].",
                                    frameIndex,
                                    sceneDepth.ordinal,
                                    sceneDepth.resourceOrdinal,
                                    sceneDepth.present,
                                    sceneDepth.viewFormat,
                                    sceneDepth.viewDimension,
                                    sceneDepth.mostDetailedMip,
                                    sceneDepth.mipLevels,
                                    sceneDepth.resourceFormat,
                                    sceneDepth.width,
                                    sceneDepth.height,
                                    sceneDepth.resourceArraySize,
                                    sceneDepthTarget.sequence,
                                    sceneDepthAge,
                                    sceneDepthTarget.resourceOrdinal,
                                    sceneDepthTarget.present,
                                    sceneDepthTarget.bindCount,
                                    sceneDepthTarget.drawCount,
                                    sceneDepthTarget.lastDrawSequence,
                                    sceneDepthTarget.viewFormat,
                                    sceneDepthTarget.viewDimension,
                                    sceneDepthTarget.mipSlice,
                                    sceneDepthTarget.resourceOrdinal != 0 &&
                                        sceneDepthTarget.resourceOrdinal ==
                                            sceneDepth.resourceOrdinal,
                                    frame.stereo[0][0],
                                    frame.stereo[0][1],
                                    frame.stereo[0][2],
                                    frame.stereo[0][3]);
                                logging::info(
                                    "Focus-shadow frame {} recentDepth sequence={} resource={} present={} view=vf{}/dim{} mip{} slice{}+{} texture=rf{} {}x{} a{} matches=[t4={},t5={}].",
                                    frameIndex,
                                    depthTarget.sequence,
                                    depthTarget.resourceOrdinal,
                                    depthTarget.present,
                                    depthTarget.viewFormat,
                                    depthTarget.viewDimension,
                                    depthTarget.mipSlice,
                                    depthTarget.firstArraySlice,
                                    depthTarget.viewArraySize,
                                    depthTarget.resourceFormat,
                                    depthTarget.width,
                                    depthTarget.height,
                                    depthTarget.resourceArraySize,
                                    depthTarget.resourceOrdinal != 0 &&
                                        depthTarget.resourceOrdinal ==
                                            alternateShadowMap.resourceOrdinal,
                                    depthTarget.resourceOrdinal != 0 &&
                                        depthTarget.resourceOrdinal ==
                                            shadowMap.resourceOrdinal);
                                const auto sourceAge =
                                    depthTarget.sequence >=
                                            shadowDepthTarget.sequence ?
                                    depthTarget.sequence -
                                        shadowDepthTarget.sequence :
                                    0;
                                logging::info(
                                    "Focus-shadow frame {} sourceDepth sequence={} age={} resource={} present={} binds={} draws={} lastDraw={} view=vf{}/dim{} mip{} slice{}+{} matchesT5={}.",
                                    frameIndex,
                                    shadowDepthTarget.sequence,
                                    sourceAge,
                                    shadowDepthTarget.resourceOrdinal,
                                    shadowDepthTarget.present,
                                    shadowDepthTarget.bindCount,
                                    shadowDepthTarget.drawCount,
                                    shadowDepthTarget.lastDrawSequence,
                                    shadowDepthTarget.viewFormat,
                                    shadowDepthTarget.viewDimension,
                                    shadowDepthTarget.mipSlice,
                                    shadowDepthTarget.firstArraySlice,
                                    shadowDepthTarget.viewArraySize,
                                    shadowDepthTarget.resourceOrdinal != 0 &&
                                        shadowDepthTarget.resourceOrdinal ==
                                            shadowMap.resourceOrdinal);
                                const auto& slices =
                                    frame.shadowMapDepthSlices;
                                logging::info(
                                    "Focus-shadow frame {} sliceEpochs currentProducer={} s0=[present={},binds={},draws={},sequences={}/{},producers={}/{}] s1=[present={},binds={},draws={},sequences={}/{},producers={}/{}] s2=[present={},binds={},draws={},sequences={}/{},producers={}/{}] s3=[present={},binds={},draws={},sequences={}/{},producers={}/{}].",
                                    frameIndex,
                                    producer.captureId,
                                    slices[0].present,
                                    slices[0].bindCount,
                                    slices[0].drawCount,
                                    slices[0].lastBindSequence,
                                    slices[0].lastDrawSequence,
                                    slices[0].producerAtLastBind,
                                    slices[0].producerAtLastDraw,
                                    slices[1].present,
                                    slices[1].bindCount,
                                    slices[1].drawCount,
                                    slices[1].lastBindSequence,
                                    slices[1].lastDrawSequence,
                                    slices[1].producerAtLastBind,
                                    slices[1].producerAtLastDraw,
                                    slices[2].present,
                                    slices[2].bindCount,
                                    slices[2].drawCount,
                                    slices[2].lastBindSequence,
                                    slices[2].lastDrawSequence,
                                    slices[2].producerAtLastBind,
                                    slices[2].producerAtLastDraw,
                                    slices[3].present,
                                    slices[3].bindCount,
                                    slices[3].drawCount,
                                    slices[3].lastBindSequence,
                                    slices[3].lastDrawSequence,
                                    slices[3].producerAtLastBind,
                                    slices[3].producerAtLastDraw);
                                logging::info(
                                    "Focus-shadow frame {} producer available={} valid={} capture={} basis=[{},{},{}|{},{},{}] current=[{},{},{}] lightA=[{},{},{}] lightB=[{},{},{}] range={}.",
                                    frameIndex,
                                    producer.available,
                                    producer.valid,
                                    producer.captureId,
                                    producer.lightBasis0[0],
                                    producer.lightBasis0[1],
                                    producer.lightBasis0[2],
                                    producer.lightBasis1[0],
                                    producer.lightBasis1[1],
                                    producer.lightBasis1[2],
                                    producer.currentCameraPosition[0],
                                    producer.currentCameraPosition[1],
                                    producer.currentCameraPosition[2],
                                    producer.lightPositionA[0],
                                    producer.lightPositionA[1],
                                    producer.lightPositionA[2],
                                    producer.lightPositionB[0],
                                    producer.lightPositionB[1],
                                    producer.lightPositionB[2],
                                    producer.lightRange);
                                logging::info(
                                    "Focus-shadow frame {} producer identity entry=0x{:X} light=0x{:X} record=0x{:X} camera=0x{:X} accumulators=[0x{:X},0x{:X}].",
                                    frameIndex,
                                    producer.shadowEntry,
                                    producer.focusLight,
                                    producer.shadowRecord,
                                    producer.shadowCamera,
                                    producer.primaryAccumulator,
                                    producer.secondaryAccumulator);
                                logging::info(
                                    "Focus-shadow frame {} producer shadowCamera=[{},{},{}] entryPosition=[{},{},{}] extent=[{},{},{}] projection=[{},{},{},{}|{},{},{},{}|{},{},{},{}].",
                                    frameIndex,
                                    producer.shadowCameraPosition[0],
                                    producer.shadowCameraPosition[1],
                                    producer.shadowCameraPosition[2],
                                    producer.shadowEntryPosition[0],
                                    producer.shadowEntryPosition[1],
                                    producer.shadowEntryPosition[2],
                                    producer.shadowEntryExtent[0],
                                    producer.shadowEntryExtent[1],
                                    producer.shadowEntryExtent[2],
                                    producer.shadowProjection[0][0],
                                    producer.shadowProjection[0][1],
                                    producer.shadowProjection[0][2],
                                    producer.shadowProjection[0][3],
                                    producer.shadowProjection[1][0],
                                    producer.shadowProjection[1][1],
                                    producer.shadowProjection[1][2],
                                    producer.shadowProjection[1][3],
                                    producer.shadowProjection[2][0],
                                    producer.shadowProjection[2][1],
                                    producer.shadowProjection[2][2],
                                    producer.shadowProjection[2][3]);
                                logging::info(
                                    "Focus-shadow frame {} valid={} light eye0=[{},{},{},{}|{},{},{},{}|{},{},{},{}] eye1W=[{},{},{}] deltaW=[{},{},{}].",
                                    frameIndex,
                                    frame.valid,
                                    b2[13][0], b2[13][1], b2[13][2], b2[13][3],
                                    b2[14][0], b2[14][1], b2[14][2], b2[14][3],
                                    b2[15][0], b2[15][1], b2[15][2], b2[15][3],
                                    b2[25][3], b2[26][3], b2[27][3],
                                    b2[25][3] - b2[13][3],
                                    b2[26][3] - b2[14][3],
                                    b2[27][3] - b2[15][3]);
                                auto layerRegister = std::size_t{ 38 };
                                const auto roundedLayer =
                                    std::round(b2[11][1]);
                                if (std::isfinite(roundedLayer) &&
                                    roundedLayer >= 0.0F &&
                                    roundedLayer <= 3.0F) {
                                    layerRegister += static_cast<std::size_t>(
                                        roundedLayer);
                                }
                                logging::info(
                                    "Focus-shadow frame {} parameters r0=[{},{},{},{}] r37=[{},{},{},{}] layer=[{},{},{},{}] r42=[{},{},{},{}] r45=[{},{},{},{}].",
                                    frameIndex,
                                    b2[0][0], b2[0][1], b2[0][2], b2[0][3],
                                    b2[37][0], b2[37][1], b2[37][2], b2[37][3],
                                    b2[layerRegister][0],
                                    b2[layerRegister][1],
                                    b2[layerRegister][2],
                                    b2[layerRegister][3],
                                    b2[42][0], b2[42][1], b2[42][2], b2[42][3],
                                    b2[45][0], b2[45][1], b2[45][2], b2[45][3]);
                                logging::info(
                                    "Focus-shadow frame {} viewRotation=[{},{},{}|{},{},{}|{},{},{}].",
                                    frameIndex,
                                    b12[0][0], b12[0][1], b12[0][2],
                                    b12[1][0], b12[1][1], b12[1][2],
                                    b12[2][0], b12[2][1], b12[2][2]);
                                logging::info(
                                    "Focus-shadow frame {} eyeOrigins=[{},{},{}|{},{},{}] projectionCenters=[{},{}].",
                                    frameIndex,
                                    b12[59][0], b12[59][1], b12[59][2],
                                    b12[60][0], b12[60][1], b12[60][2],
                                    b12[32][3], b12[36][3]);
                                logging::info(
                                    "Focus-shadow frame {} regularReconstruction eye0=[{},{},{},{}|{},{},{},{}|{},{},{},{}|{},{},{},{}].",
                                    frameIndex,
                                    b12[32][0], b12[32][1], b12[32][2], b12[32][3],
                                    b12[33][0], b12[33][1], b12[33][2], b12[33][3],
                                    b12[34][0], b12[34][1], b12[34][2], b12[34][3],
                                    b12[35][0], b12[35][1], b12[35][2], b12[35][3]);
                                logging::info(
                                    "Focus-shadow frame {} regularReconstruction eye1=[{},{},{},{}|{},{},{},{}|{},{},{},{}|{},{},{},{}].",
                                    frameIndex,
                                    b12[36][0], b12[36][1], b12[36][2], b12[36][3],
                                    b12[37][0], b12[37][1], b12[37][2], b12[37][3],
                                    b12[38][0], b12[38][1], b12[38][2], b12[38][3],
                                    b12[39][0], b12[39][1], b12[39][2], b12[39][3]);
                            }
                        }
                    }

                    const auto count = shaderCatalog.publishedCount();
                    for (std::size_t index = 0; index < count; ++index) {
                        auto* record = shaderCatalog.recordAt(index);
                        if (!record ||
                            record->captureState.load(
                                std::memory_order_acquire) != 2) {
                            continue;
                        }
                        auto expected = false;
                        if (!record->contractReported.compare_exchange_strong(
                                expected,
                                true,
                                std::memory_order_acq_rel)) {
                            continue;
                        }
                        reportRecord(*record);
                    }
                } catch (const std::exception& error) {
                    logging::warn("Reporter cycle failed: {}", error.what());
                } catch (...) {
                    logging::warn("Reporter cycle failed unexpectedly.");
                }
            }
        }
    }

    bool installEarlyD3D11Probe() noexcept
    {
        try {
            if (importInstalled.load(std::memory_order_acquire)) {
                return true;
            }
            auto** import = findMainModuleImport(
                "d3d11.dll",
                "D3D11CreateDeviceAndSwapChain");
            const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
            const auto exported = d3d11 ? GetProcAddress(
                d3d11,
                "D3D11CreateDeviceAndSwapChain") : nullptr;
            if (!import || !exported || *import != exported ||
                !isExecutableAddress(exported) ||
                !addressBelongsToModule(exported, d3d11)) {
                logging::critical(
                    "Fallout4VR D3D11 import identity/independence gate failed; another renderer may already own it.");
                return false;
            }
            originalCreateDeviceAndSwapChain =
                reinterpret_cast<D3D11CreateDeviceAndSwapChainFunction>(
                    exported);
            if (!patchPointer(
                    import,
                    exported,
                    reinterpret_cast<void*>(&hookCreateDeviceAndSwapChain))) {
                originalCreateDeviceAndSwapChain = nullptr;
                logging::critical(
                    "Fallout4VR D3D11 creation import patch failed.");
                return false;
            }
            deviceCreationImportCell = import;
            deviceCreationImportReplacement =
                reinterpret_cast<void*>(&hookCreateDeviceAndSwapChain);
            importInstalled.store(true, std::memory_order_release);
            logging::info(
                "Installed exact Fallout4VR D3D11 creation import observation hook.");
            return true;
        } catch (const std::exception& error) {
            logging::critical("D3D11 probe bootstrap failed: {}", error.what());
        } catch (...) {
            logging::critical("D3D11 probe bootstrap failed unexpectedly.");
        }
        return false;
    }

    bool startProbeReporter() noexcept
    {
        try {
            auto expected = false;
            if (!reporterStarted.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel)) {
                return true;
            }
            static auto* reporter = new std::jthread(reporterMain);
            if (!reporter->joinable()) {
                reporterStarted.store(false, std::memory_order_release);
                return false;
            }
            logging::info(
                "Started five-second out-of-band shader contract reporter.");
            return true;
        } catch (const std::exception& error) {
            reporterStarted.store(false, std::memory_order_release);
            logging::warn("Reporter startup failed: {}", error.what());
        } catch (...) {
            reporterStarted.store(false, std::memory_order_release);
            logging::warn("Reporter startup failed unexpectedly.");
        }
        return false;
    }

    ProbeSnapshot probeSnapshot() noexcept
    {
        const auto importOwned =
            importInstalled.load(std::memory_order_acquire) &&
            deviceCreationImportCell &&
            *deviceCreationImportCell == deviceCreationImportReplacement;
        const auto methodsOwned =
            methodHooksInstalled.load(std::memory_order_acquire) &&
            std::all_of(
                methodDetours.begin(),
                methodDetours.end(),
                detourPatchOwned);
        return {
            .importInstalled = importOwned,
            .deviceCaptured = deviceCaptured.load(std::memory_order_acquire),
            .methodHooksInstalled = methodsOwned,
            .deviceCreationCalls =
                deviceCreationCalls.load(std::memory_order_relaxed),
            .shaderCount = shaderCatalog.publishedCount(),
            .droppedShaderCount = shaderCatalog.droppedCount(),
            .saoRawAoReplacementAttempts =
                saoRawAoReplacementAttempts.load(std::memory_order_relaxed),
            .saoRawAoReplacementAccepted =
                saoRawAoReplacementAccepted.load(std::memory_order_relaxed),
            .saoRawAoStockFallbacks =
                saoRawAoStockFallbacks.load(std::memory_order_relaxed),
            .saoBlurReplacementAttempts =
                saoBlurReplacementAttempts.load(std::memory_order_relaxed),
            .saoBlurReplacementAccepted =
                saoBlurReplacementAccepted.load(std::memory_order_relaxed),
            .saoBlurStockFallbacks =
                saoBlurStockFallbacks.load(std::memory_order_relaxed),
            .sslrBlurVertexReplacementAttempts =
                sslrBlurVertexReplacementAttempts.load(
                    std::memory_order_relaxed),
            .sslrBlurVertexReplacementAccepted =
                sslrBlurVertexReplacementAccepted.load(
                    std::memory_order_relaxed),
            .sslrBlurVertexStockFallbacks =
                sslrBlurVertexStockFallbacks.load(
                    std::memory_order_relaxed),
            .sslrPrepassReplacementAttempts =
                sslrPrepassReplacementAttempts.load(
                    std::memory_order_relaxed),
            .sslrPrepassReplacementAccepted =
                sslrPrepassReplacementAccepted.load(
                    std::memory_order_relaxed),
            .sslrPrepassStockFallbacks =
                sslrPrepassStockFallbacks.load(
                    std::memory_order_relaxed),
            .sslrRaytraceReplacementAttempts =
                sslrRaytraceReplacementAttempts.load(
                    std::memory_order_relaxed),
            .sslrRaytraceReplacementAccepted =
                sslrRaytraceReplacementAccepted.load(
                    std::memory_order_relaxed),
            .sslrRaytraceStockFallbacks =
                sslrRaytraceStockFallbacks.load(
                    std::memory_order_relaxed),
            .reflectionCompositeReplacementAttempts =
                reflectionCompositeReplacementAttempts.load(
                    std::memory_order_relaxed),
            .reflectionCompositeReplacementAccepted =
                reflectionCompositeReplacementAccepted.load(
                    std::memory_order_relaxed),
            .reflectionCompositeStockFallbacks =
                reflectionCompositeStockFallbacks.load(
                    std::memory_order_relaxed),
            .waterReflectionReplacementAttempts =
                waterReflectionReplacementAttempts.load(
                    std::memory_order_relaxed),
            .waterReflectionReplacementAccepted =
                waterReflectionReplacementAccepted.load(
                    std::memory_order_relaxed),
            .waterReflectionStockFallbacks =
                waterReflectionStockFallbacks.load(
                    std::memory_order_relaxed),
        };
    }
}
