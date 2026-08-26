#include "PCH.h"

#include "runtime/VisualFeatureController.h"

#include "config/VisualFeaturePolicy.h"
#include "diagnostics/ShadowPhase0Profiler.h"
#include "support/Logger.h"

#include <condition_variable>
#include <fstream>
#include <iterator>
#include <mutex>
#include <span>
#include <sstream>

namespace gpfix::runtime
{
    namespace
    {
        using config::VisualFeaturePolicy;
        using config::SaoMode;

        constexpr auto kPollInterval = std::chrono::milliseconds(250);
        constexpr std::uintptr_t kIniSettingVtableRva = 0x02C81230;
        constexpr std::uintptr_t kIniPrefSettingVtableRva = 0x02C8C1B0;
        constexpr std::uintptr_t kRendererConfigRva = 0x068787F0;
        constexpr std::uintptr_t kImageSpaceManagerPointerRva = 0x068789E8;
        constexpr std::uintptr_t kSunbeamsAvailabilityRva = 0x0689AC94;
        constexpr std::uintptr_t kShadowAccumulationSetterRva = 0x028751C0;
        constexpr std::uintptr_t kShadowAccumulationGetterRva = 0x028751D0;
        constexpr std::uintptr_t kShadowAccumulationGateRva = 0x06886C58;
        constexpr std::uintptr_t kShadowAccumulationPoolRva = 0x06886C60;
        constexpr std::uintptr_t kSaoEffectVtableRva = 0x030B8FD8;
        std::atomic<SaoMode> saoModeValue{ SaoMode::corrected };
        std::atomic_bool extendedWorldFarPlane{ true };
        std::atomic_bool sslrFullFix{ true };
        std::atomic_bool sslrWorldRadiance{ true };
        std::atomic_bool cubemapStereoFix{ true };
        std::atomic<ReflectionWorldMode> reflectionWorldModeValue{
            ReflectionWorldMode::rawSslr
        };
        std::atomic_bool focusShadowResourceFix{ true };
        std::atomic_bool waterReflectionStereoFix{ true };
        std::atomic_bool farWaterReflectionStereoFix{ true };
        std::atomic_bool waterReflectionRayDiagnostic{};
        std::atomic_bool stockShadowAccumulation{};

        enum class PolicyField : std::uint8_t
        {
            kPrecipitationOcclusion,
            kImageSpaceModifiers,
            kSao,
            kScreenSpaceReflections,
            kScreenSpaceSubsurfaceScattering,
            kLensFlare,
            kFocusShadows,
            kSunbeams
        };

        struct SettingDescriptor final
        {
            const char* name;
            std::uintptr_t recordRva;
            std::uintptr_t nameRva;
            std::uintptr_t vtableRva;
            PolicyField field;
        };

        constexpr std::array kSettings{
            SettingDescriptor{
                "bPrecipitationOcclusion:VRDisplay",
                0x03740E38,
                0x02CF4248,
                kIniPrefSettingVtableRva,
                PolicyField::kPrecipitationOcclusion },
            SettingDescriptor{
                "bVrAllowFocusShadows:VRDisplay",
                0x037C69F8,
                0x02D78D48,
                kIniSettingVtableRva,
                PolicyField::kFocusShadows },
            SettingDescriptor{
                "bAllowImageSpaceModifiers:VRDisplay",
                0x037C6A10,
                0x02D78D68,
                kIniSettingVtableRva,
                PolicyField::kImageSpaceModifiers },
            SettingDescriptor{
                "bUseSunbeams:Display",
                0x037C76E8,
                0x02D7A3C0,
                kIniSettingVtableRva,
                PolicyField::kSunbeams },
            SettingDescriptor{
                "bVrAllowSAO:VRDisplay",
                0x03924D50,
                0x030B9658,
                kIniSettingVtableRva,
                PolicyField::kSao },
            SettingDescriptor{
                "bSAOEnable:Display",
                0x03924D68,
                0x030B9670,
                kIniPrefSettingVtableRva,
                PolicyField::kSao },
            SettingDescriptor{
                "bLensFlareVr:VrDisplay",
                0x03924EB8,
                0x030B9810,
                kIniSettingVtableRva,
                PolicyField::kLensFlare },
            SettingDescriptor{
                "bLensFlare:ImageSpace",
                0x03924ED0,
                0x030B9828,
                kIniPrefSettingVtableRva,
                PolicyField::kLensFlare },
            SettingDescriptor{
                "bVrAllowScreenSpaceReflections:VRDisplay",
                0x039255F0,
                0x030BA1F0,
                kIniSettingVtableRva,
                PolicyField::kScreenSpaceReflections },
            SettingDescriptor{
                "bVrAllowScreenSpaceSubsurfaceScattering:VRDisplay",
                0x03925608,
                0x030BA220,
                kIniSettingVtableRva,
                PolicyField::kScreenSpaceSubsurfaceScattering },
        };

        [[nodiscard]] bool requestedValue(
            const VisualFeaturePolicy& policy,
            const PolicyField field) noexcept
        {
            switch (field) {
            case PolicyField::kPrecipitationOcclusion:
                return policy.precipitationOcclusion;
            case PolicyField::kImageSpaceModifiers:
                return policy.imageSpaceModifiers;
            case PolicyField::kSao:
                return policy.sao;
            case PolicyField::kScreenSpaceReflections:
                return policy.screenSpaceReflections;
            case PolicyField::kScreenSpaceSubsurfaceScattering:
                return policy.screenSpaceSubsurfaceScattering;
            case PolicyField::kLensFlare:
                return policy.lensFlare;
            case PolicyField::kFocusShadows:
                return policy.focusShadows;
            case PolicyField::kSunbeams:
                return policy.sunbeams;
            }
            return false;
        }

        [[nodiscard]] bool readableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) == 0 ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto begin = reinterpret_cast<std::uintptr_t>(address);
            const auto regionBegin =
                reinterpret_cast<std::uintptr_t>(information.BaseAddress);
            const auto regionEnd = regionBegin + information.RegionSize;
            return begin >= regionBegin && begin <= regionEnd &&
                size <= regionEnd - begin;
        }

        [[nodiscard]] bool writableRange(
            const void* address,
            const std::size_t size) noexcept
        {
            if (!readableRange(address, size)) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            (void)VirtualQuery(address, &information, sizeof(information));
            constexpr DWORD writableMask = PAGE_READWRITE |
                PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
            return (information.Protect & writableMask) != 0;
        }

        void writeBoolean(std::uint8_t* destination, const bool value) noexcept
        {
            (void)InterlockedExchange8(
                reinterpret_cast<volatile char*>(destination),
                value ? 1 : 0);
        }

        class VisualFeatureController final
        {
        public:
            [[nodiscard]] static VisualFeatureController& get() noexcept
            {
                static auto* controller = new VisualFeatureController();
                return *controller;
            }

            [[nodiscard]] bool start() noexcept
            {
                auto expected = false;
                if (!started_.compare_exchange_strong(
                        expected,
                        true,
                        std::memory_order_acq_rel)) {
                    return contractValid_;
                }

                moduleBase_ = reinterpret_cast<std::uintptr_t>(
                    GetModuleHandleW(nullptr));
                if (!validateContract()) {
                    started_.store(false, std::memory_order_release);
                    return false;
                }

                configPath_ = resolveConfigPath();
                if (!configPath_.empty()) {
                    ensureConfigExists();
                    reloadIfChanged(true);
                } else {
                    logging::warn(
                        "Visual gate controller could not resolve GPFIX.ini; built-in defaults remain active without hot reload.");
                }
                applyPolicy(activePolicy_);

                try {
                    monitor_ = std::jthread(
                        [this](const std::stop_token stopToken) noexcept {
                            monitorMain(stopToken);
                        });
                    logging::info(
                        "Visual controller started; GPFIX owns 8 requested gates plus main-world, complete SSLR, and native-water stereo/diagnostic controls and hot-reloads '{}' every 250 ms.",
                        configPath_.empty() ? "<unresolved>" :
                            configPath_.string());
                    return true;
                } catch (const std::exception& error) {
                    logging::warn(
                        "Visual gate hot-reload monitor could not start: {}; startup policy remains active.",
                        error.what());
                    return true;
                } catch (...) {
                    logging::warn(
                        "Visual gate hot-reload monitor could not start; startup policy remains active.");
                    return true;
                }
            }

            VisualFeatureController(const VisualFeatureController&) = delete;
            VisualFeatureController& operator=(
                const VisualFeatureController&) = delete;

        private:
            VisualFeatureController() = default;

            [[nodiscard]] std::filesystem::path resolveConfigPath() noexcept
            {
                try {
                    PWSTR documentsPath = nullptr;
                    if (FAILED(SHGetKnownFolderPath(
                            FOLDERID_Documents,
                            KF_FLAG_DEFAULT,
                            nullptr,
                            &documentsPath)) ||
                        !documentsPath) {
                        return {};
                    }
                    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)>
                        documents{ documentsPath, &CoTaskMemFree };
                    return std::filesystem::path(documents.get()) /
                        L"My Games" / L"Fallout4VR" / L"GPFIX.ini";
                } catch (...) {
                    return {};
                }
            }

            void ensureConfigExists() noexcept
            {
                try {
                    std::error_code existsError;
                    if (std::filesystem::exists(configPath_, existsError)) {
                        return;
                    }
                    std::filesystem::create_directories(
                        configPath_.parent_path());
                    std::ofstream output(
                        configPath_,
                        std::ios::binary | std::ios::out | std::ios::trunc);
                    if (!output) {
                        logging::warn(
                            "Could not create '{}'; built-in visual gate defaults remain active.",
                            configPath_.string());
                        return;
                    }
                    output << config::visualFeaturePolicyTemplate();
                    output.flush();
                    if (!output) {
                        logging::warn(
                            "Could not finish writing '{}'; built-in visual gate defaults remain active.",
                            configPath_.string());
                        return;
                    }
                    logging::info(
                        "Created GPFIX-owned visual gate configuration '{}'.",
                        configPath_.string());
                } catch (const std::exception& error) {
                    logging::warn(
                        "Could not create GPFIX.ini: {}; built-in visual gate defaults remain active.",
                        error.what());
                } catch (...) {
                    logging::warn(
                        "Could not create GPFIX.ini; built-in visual gate defaults remain active.");
                }
            }

            void monitorMain(const std::stop_token stopToken) noexcept
            {
                std::unique_lock lock(monitorMutex_);
                while (!stopToken.stop_requested()) {
                    monitorWake_.wait_for(
                        lock,
                        stopToken,
                        kPollInterval,
                        []() noexcept { return false; });
                    if (stopToken.stop_requested()) {
                        break;
                    }
                    lock.unlock();
                    if (!configPath_.empty()) {
                        reloadIfChanged(false);
                    }
                    if (contractValid_) {
                        applyPolicy(activePolicy_);
                    }
                    lock.lock();
                }
            }

            void reloadIfChanged(const bool force) noexcept
            {
                try {
                    std::error_code timeError;
                    const auto writeTime = std::filesystem::last_write_time(
                        configPath_,
                        timeError);
                    if (timeError) {
                        publishRejection(
                            "could not inspect GPFIX.ini: " +
                            timeError.message());
                        return;
                    }
                    if (!force && acceptedWriteTime_ &&
                        *acceptedWriteTime_ == writeTime) {
                        return;
                    }

                    std::error_code sizeError;
                    const auto sizeBefore = std::filesystem::file_size(
                        configPath_,
                        sizeError);
                    if (sizeError || sizeBefore > 1024 * 1024) {
                        publishRejection(
                            sizeError ?
                                "could not size GPFIX.ini: " +
                                    sizeError.message() :
                                "GPFIX.ini exceeds the 1 MiB safety limit");
                        return;
                    }
                    std::ifstream input(configPath_, std::ios::binary);
                    if (!input) {
                        publishRejection("could not open GPFIX.ini");
                        return;
                    }
                    std::string source{
                        std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>{} };
                    if (!input.eof() && input.fail()) {
                        publishRejection("could not read GPFIX.ini");
                        return;
                    }

                    std::error_code stableTimeError;
                    std::error_code stableSizeError;
                    const auto stableWriteTime =
                        std::filesystem::last_write_time(
                            configPath_,
                            stableTimeError);
                    const auto stableSize = std::filesystem::file_size(
                        configPath_,
                        stableSizeError);
                    if (stableTimeError || stableSizeError ||
                        stableWriteTime != writeTime ||
                        stableSize != sizeBefore || source.size() != sizeBefore) {
                        publishRejection(
                            "GPFIX.ini changed while it was being read; retrying after the save settles");
                        return;
                    }

                    const auto parsed =
                        config::parseVisualFeaturePolicy(source);
                    if (!parsed.policy) {
                        publishRejection(parsed.diagnostic);
                        return;
                    }
                    const auto changed = *parsed.policy != activePolicy_;
                    activePolicy_ = *parsed.policy;
                    acceptedWriteTime_ = writeTime;
                    lastRejection_.clear();
                    applyPolicy(activePolicy_);
                    if (force || changed) {
                        logging::info(
                            "Applied GPFIX policy: precipitation={}, imageModifiers={}, SAO={}, SSR={}, screenSpaceSSS={}, lensFlare={}, focusShadows={}, sunbeams={}, saoMode={}, extendedWorldFarPlane={}, sslrFullFix={}, sslrWorldRadiance={}, cubemapStereoFix={}, rawReflectionWorld={}, rawCubemapWorld={}, focusShadowResourceFix={}, waterStereoFix={}, farWaterStereoFix={}, waterRayDiagnostic={}, shadowProfilerLevel={}, stockShadowAccumulation={}.",
                            activePolicy_.precipitationOcclusion,
                            activePolicy_.imageSpaceModifiers,
                            activePolicy_.sao,
                            activePolicy_.screenSpaceReflections,
                            activePolicy_.screenSpaceSubsurfaceScattering,
                            activePolicy_.lensFlare,
                            activePolicy_.focusShadows,
                            activePolicy_.sunbeams,
                            static_cast<std::uint32_t>(
                                activePolicy_.saoMode),
                            activePolicy_.extendedWorldFarPlane,
                            activePolicy_.sslrFullFix,
                            activePolicy_.sslrWorldRadiance,
                            activePolicy_.cubemapStereoFix,
                            activePolicy_.rawReflectionWorld,
                            activePolicy_.rawCubemapWorld,
                            activePolicy_.focusShadowResourceFix,
                            activePolicy_.waterReflectionStereoFix,
                            activePolicy_.farWaterReflectionStereoFix,
                            activePolicy_.waterReflectionRayDiagnostic,
                            activePolicy_.shadowProfilerLevel,
                            activePolicy_.stockShadowAccumulation);
                    }
                } catch (const std::exception& error) {
                    publishRejection(error.what());
                } catch (...) {
                    publishRejection("unknown GPFIX.ini reload failure");
                }
            }

            void publishRejection(const std::string& diagnostic) noexcept
            {
                if (diagnostic == lastRejection_) {
                    return;
                }
                lastRejection_ = diagnostic;
                logging::warn(
                    "Rejected GPFIX.ini reload: {}; the last valid visual gate policy remains active.",
                    diagnostic);
            }

            [[nodiscard]] bool validateRipTarget(
                const std::uintptr_t instructionRva,
                const std::span<const std::uint8_t> opcode,
                const std::size_t displacementOffset,
                const std::size_t instructionLength,
                const std::uintptr_t expectedTargetRva) const noexcept
            {
                const auto* instruction = reinterpret_cast<const std::uint8_t*>(
                    moduleBase_ + instructionRva);
                if (!readableRange(instruction, instructionLength) ||
                    opcode.size() > instructionLength ||
                    std::memcmp(instruction, opcode.data(), opcode.size()) != 0 ||
                    displacementOffset + sizeof(std::int32_t) >
                        instructionLength) {
                    return false;
                }
                std::int32_t displacement{};
                std::memcpy(
                    &displacement,
                    instruction + displacementOffset,
                    sizeof(displacement));
                const auto target = moduleBase_ + instructionRva +
                    instructionLength + displacement;
                return target == moduleBase_ + expectedTargetRva;
            }

            [[nodiscard]] bool validateContract() noexcept
            {
                if (!moduleBase_) {
                    logging::critical(
                        "Visual gate contract rejected: Fallout4VR module base is unavailable.");
                    return false;
                }
                for (const auto& setting : kSettings) {
                    const auto* record = reinterpret_cast<const std::uint8_t*>(
                        moduleBase_ + setting.recordRva);
                    if (!readableRange(record, 0x18) ||
                        !writableRange(record + 8, 1)) {
                        logging::critical(
                            "Visual gate contract rejected: setting record '{}' is inaccessible.",
                            setting.name);
                        return false;
                    }
                    std::uintptr_t vtable{};
                    std::uintptr_t namePointer{};
                    std::memcpy(&vtable, record, sizeof(vtable));
                    std::memcpy(
                        &namePointer,
                        record + 0x10,
                        sizeof(namePointer));
                    const auto expectedNameSize =
                        std::strlen(setting.name) + 1;
                    if (vtable != moduleBase_ + setting.vtableRva ||
                        namePointer != moduleBase_ + setting.nameRva ||
                        !readableRange(
                            reinterpret_cast<const void*>(namePointer),
                            expectedNameSize) ||
                        std::memcmp(
                            reinterpret_cast<const char*>(namePointer),
                            setting.name,
                            expectedNameSize) != 0 ||
                        record[8] > 1) {
                        logging::critical(
                            "Visual gate contract rejected: setting record '{}' failed identity validation.",
                            setting.name);
                        return false;
                    }
                }

                constexpr std::array<std::uint8_t, 2> compareRip{ 0x80, 0x3D };
                constexpr std::array<std::uint8_t, 3> loadRip{
                    0x0F, 0xB6, 0x05 };
                constexpr std::array<std::uint8_t, 3> leaRip{
                    0x48, 0x8D, 0x05 };
                constexpr std::array<std::uint8_t, 3> storeRip{
                    0x48, 0x89, 0x05 };
                constexpr std::array<std::uint8_t, 2> byteStoreRip{
                    0x88, 0x0D };
                if (!validateRipTarget(
                        0x0288D68F, compareRip, 2, 7, 0x03924D58) ||
                    !validateRipTarget(
                        0x0288D69D, compareRip, 2, 7, 0x03924D70) ||
                    !validateRipTarget(
                        0x0288D953, compareRip, 2, 7, 0x03924EC0) ||
                    !validateRipTarget(
                        0x0288D95C, compareRip, 2, 7, 0x03924ED8) ||
                    !validateRipTarget(
                        0x0288DA2E, loadRip, 3, 7, 0x039255F8) ||
                    !validateRipTarget(
                        0x0288DA3B, loadRip, 3, 7, 0x03925610) ||
                    !validateRipTarget(
                        0x027AEEB0, leaRip, 3, 7, kRendererConfigRva) ||
                    !validateRipTarget(
                        0x027F4F0A,
                        storeRip,
                        3,
                        7,
                        kImageSpaceManagerPointerRva) ||
                    !validateRipTarget(
                        kShadowAccumulationSetterRva,
                        byteStoreRip,
                        2,
                        6,
                        kShadowAccumulationGateRva) ||
                    !validateRipTarget(
                        kShadowAccumulationGetterRva,
                        loadRip,
                        3,
                        7,
                        kShadowAccumulationGateRva) ||
                    !validateRipTarget(
                        0x0288D156,
                        compareRip,
                        2,
                        7,
                        kSunbeamsAvailabilityRva)) {
                    logging::critical(
                        "Visual gate contract rejected: Fallout4VR consumer signatures do not match 1.2.72.0.");
                    return false;
                }

                constexpr std::array<std::uint8_t, 3> saoStore{
                    0x88, 0x42, 0x32 };
                constexpr std::array<std::uint8_t, 6> lensStore{
                    0x88, 0x8A, 0xEC, 0x00, 0x00, 0x00 };
                constexpr std::array<std::uint8_t, 6> ssrStore{
                    0x88, 0x82, 0x1C, 0x01, 0x00, 0x00 };
                constexpr std::array<std::uint8_t, 6> sssStore{
                    0x88, 0x82, 0x1D, 0x01, 0x00, 0x00 };
                const auto exact = [this](
                                       const std::uintptr_t rva,
                                       const auto& expected) noexcept {
                    const auto* address = reinterpret_cast<const std::uint8_t*>(
                        moduleBase_ + rva);
                    return readableRange(address, expected.size()) &&
                        std::memcmp(
                            address,
                            expected.data(),
                            expected.size()) == 0;
                };
                if (!exact(0x0288D6AC, saoStore) ||
                    !exact(0x0288D96F, lensStore) ||
                    !exact(0x0288DA35, ssrStore) ||
                    !exact(0x0288DA42, sssStore) ||
                    !writableRange(
                        reinterpret_cast<void*>(
                            moduleBase_ + kRendererConfigRva + 0x32),
                        1) ||
                    !writableRange(
                        reinterpret_cast<void*>(
                            moduleBase_ + kSunbeamsAvailabilityRva),
                        1) ||
                    !writableRange(
                        reinterpret_cast<void*>(
                            moduleBase_ + kShadowAccumulationGateRva),
                        1) ||
                    !readableRange(
                        reinterpret_cast<void*>(
                            moduleBase_ + kShadowAccumulationPoolRva),
                        sizeof(std::uintptr_t))) {
                    logging::critical(
                        "Visual gate contract rejected: effective runtime targets failed validation.");
                    return false;
                }

                contractValid_ = true;
                logging::info(
                    "Visual gate memory contract passed: 10 setting records, renderer snapshot, SAO instance path, and sunbeams availability are verified.");
                return true;
            }

            void applyPolicy(const VisualFeaturePolicy& policy) noexcept
            {
                if (!contractValid_) {
                    return;
                }
                for (const auto& setting : kSettings) {
                    const auto preserveStartupCapability =
                        setting.field == PolicyField::kSao ||
                        setting.field == PolicyField::kScreenSpaceReflections ||
                        setting.field ==
                            PolicyField::kScreenSpaceSubsurfaceScattering ||
                        setting.field == PolicyField::kLensFlare ||
                        setting.field == PolicyField::kSunbeams;
                    writeBoolean(
                        reinterpret_cast<std::uint8_t*>(
                            moduleBase_ + setting.recordRva + 8),
                        preserveStartupCapability ? true :
                            requestedValue(policy, setting.field));
                }

                auto* renderer = reinterpret_cast<std::uint8_t*>(
                    moduleBase_ + kRendererConfigRva);
                writeBoolean(renderer + 0x32, policy.sao);
                writeBoolean(renderer + 0xEC, policy.lensFlare);
                writeBoolean(
                    renderer + 0x11C,
                    policy.screenSpaceReflections);
                writeBoolean(
                    renderer + 0x11D,
                    policy.screenSpaceSubsurfaceScattering);
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + kSunbeamsAvailabilityRva),
                    policy.sunbeams);
                saoModeValue.store(
                    policy.saoMode,
                    std::memory_order_release);
                extendedWorldFarPlane.store(
                    policy.extendedWorldFarPlane,
                    std::memory_order_release);
                sslrFullFix.store(
                    policy.sslrFullFix,
                    std::memory_order_release);
                sslrWorldRadiance.store(
                    policy.sslrWorldRadiance,
                    std::memory_order_release);
                cubemapStereoFix.store(
                    policy.cubemapStereoFix,
                    std::memory_order_release);
                const auto reflectionMode = policy.rawReflectionWorld ?
                    ReflectionWorldMode::rawSslr :
                    (policy.rawCubemapWorld ?
                        ReflectionWorldMode::rawCubemap :
                        ReflectionWorldMode::corrected);
                reflectionWorldModeValue.store(
                    reflectionMode,
                    std::memory_order_release);
                focusShadowResourceFix.store(
                    policy.focusShadowResourceFix,
                    std::memory_order_release);
                waterReflectionStereoFix.store(
                    policy.waterReflectionStereoFix,
                    std::memory_order_release);
                farWaterReflectionStereoFix.store(
                    policy.farWaterReflectionStereoFix,
                    std::memory_order_release);
                waterReflectionRayDiagnostic.store(
                    policy.waterReflectionRayDiagnostic,
                    std::memory_order_release);
                diagnostics::setShadowProfilerLevel(
                    policy.shadowProfilerLevel);
                auto enableStockAccumulation =
                    policy.stockShadowAccumulation;
                if (enableStockAccumulation) {
                    std::uintptr_t pool{};
                    std::memcpy(
                        &pool,
                        reinterpret_cast<const void*>(
                            moduleBase_ + kShadowAccumulationPoolRva),
                        sizeof(pool));
                    if (!pool || !readableRange(
                            reinterpret_cast<const void*>(pool),
                            sizeof(std::uintptr_t))) {
                        enableStockAccumulation = false;
                        if (!shadowAccumulationPoolFailureLogged_) {
                            shadowAccumulationPoolFailureLogged_ = true;
                            logging::critical(
                                "Stock shadow accumulation remains disabled because its verified worker pool is unavailable.");
                        }
                    }
                }
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(
                        moduleBase_ + kShadowAccumulationGateRva),
                    enableStockAccumulation);
                stockShadowAccumulation.store(
                    enableStockAccumulation,
                    std::memory_order_release);
                refreshSaoEffect(policy.sao);
            }

            void refreshSaoEffect(const bool enabled) noexcept
            {
                const auto* managerPointer = reinterpret_cast<
                    const std::uintptr_t*>(
                    moduleBase_ + kImageSpaceManagerPointerRva);
                if (!readableRange(managerPointer, sizeof(*managerPointer))) {
                    return;
                }
                std::uintptr_t manager{};
                std::memcpy(&manager, managerPointer, sizeof(manager));
                if (!manager || !readableRange(
                        reinterpret_cast<const void*>(manager), 0xBD)) {
                    return;
                }
                if (*reinterpret_cast<const std::uint8_t*>(manager + 0xBC) ==
                    0) {
                    return;
                }
                std::uintptr_t effects{};
                std::memcpy(
                    &effects,
                    reinterpret_cast<const void*>(manager + 0x18),
                    sizeof(effects));
                // The factory grows the array to count 0x48, then stores the
                // CS SAO object at byte offset 0x238: zero-based slot 0x47.
                constexpr std::size_t saoEffectIndex = 0x47;
                if (!effects || !readableRange(
                        reinterpret_cast<const void*>(
                            effects + saoEffectIndex * sizeof(std::uintptr_t)),
                        sizeof(std::uintptr_t))) {
                    return;
                }
                std::uintptr_t effect{};
                std::memcpy(
                    &effect,
                    reinterpret_cast<const void*>(
                        effects + saoEffectIndex * sizeof(std::uintptr_t)),
                    sizeof(effect));
                if (!effect || !readableRange(
                        reinterpret_cast<const void*>(effect), 0x121) ||
                    !writableRange(
                        reinterpret_cast<const void*>(effect + 8), 1)) {
                    return;
                }
                std::uintptr_t vtable{};
                std::memcpy(
                    &vtable,
                    reinterpret_cast<const void*>(effect),
                    sizeof(vtable));
                if (vtable != moduleBase_ + kSaoEffectVtableRva) {
                    if (!saoIdentityFailureLogged_) {
                        saoIdentityFailureLogged_ = true;
                        logging::critical(
                            "SAO live apply rejected: effect slot 0x47 has an unexpected vtable; source and renderer gates remain controlled.");
                    }
                    return;
                }
                writeBoolean(
                    reinterpret_cast<std::uint8_t*>(effect + 8),
                    enabled);
            }

            std::uintptr_t moduleBase_{};
            std::filesystem::path configPath_;
            std::optional<std::filesystem::file_time_type> acceptedWriteTime_;
            std::string lastRejection_;
            VisualFeaturePolicy activePolicy_;
            bool contractValid_{};
            bool saoIdentityFailureLogged_{};
            bool shadowAccumulationPoolFailureLogged_{};
            std::atomic_bool started_{};
            std::mutex monitorMutex_;
            std::condition_variable_any monitorWake_;
            std::jthread monitor_;
        };
    }

    bool startVisualFeatureController() noexcept
    {
        return VisualFeatureController::get().start();
    }

    config::SaoMode saoMode() noexcept
    {
        return saoModeValue.load(std::memory_order_acquire);
    }

    bool extendedWorldFarPlaneEnabled() noexcept
    {
        return extendedWorldFarPlane.load(std::memory_order_acquire);
    }

    bool sslrFullFixEnabled() noexcept
    {
        return sslrFullFix.load(std::memory_order_acquire);
    }

    bool sslrWorldRadianceEnabled() noexcept
    {
        return sslrWorldRadiance.load(std::memory_order_acquire);
    }

    bool cubemapStereoFixEnabled() noexcept
    {
        return cubemapStereoFix.load(std::memory_order_acquire);
    }

    ReflectionWorldMode reflectionWorldMode() noexcept
    {
        return reflectionWorldModeValue.load(std::memory_order_acquire);
    }

    bool focusShadowResourceFixEnabled() noexcept
    {
        return focusShadowResourceFix.load(std::memory_order_acquire);
    }

    bool waterReflectionStereoFixEnabled() noexcept
    {
        return waterReflectionStereoFix.load(std::memory_order_acquire);
    }

    bool farWaterReflectionStereoFixEnabled() noexcept
    {
        return farWaterReflectionStereoFix.load(
            std::memory_order_acquire);
    }

    bool waterReflectionRayDiagnosticEnabled() noexcept
    {
        return waterReflectionRayDiagnostic.load(
            std::memory_order_acquire);
    }

    bool stockShadowAccumulationEnabled() noexcept
    {
        return stockShadowAccumulation.load(std::memory_order_acquire);
    }
}
