#include "PCH.h"

#include "support/Logger.h"

#include <spdlog/sinks/rotating_file_sink.h>

namespace gpfix::logging
{
    namespace
    {
        std::shared_ptr<spdlog::logger>& loggerStorage() noexcept
        {
            static auto* storage = new std::shared_ptr<spdlog::logger>();
            return *storage;
        }

        std::optional<std::filesystem::path> logPath() noexcept
        {
            PWSTR documentsPath = nullptr;
            if (FAILED(SHGetKnownFolderPath(
                    FOLDERID_Documents,
                    KF_FLAG_DEFAULT,
                    nullptr,
                    &documentsPath)) ||
                !documentsPath) {
                return std::nullopt;
            }
            std::filesystem::path path{ documentsPath };
            CoTaskMemFree(documentsPath);
            path /= L"My Games";
            path /= L"Fallout4VR";
            path /= L"F4SE";
            path /= L"GPFIX.log";
            return path;
        }
    }

    bool init() noexcept
    {
        try {
            auto& storage = loggerStorage();
            if (storage) {
                return true;
            }
            const auto path = logPath();
            if (!path) {
                OutputDebugStringA("GPFIX: Documents path lookup failed.\n");
                return false;
            }
            std::filesystem::create_directories(path->parent_path());
            auto sink =
                std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                    path->string(),
                    8 * 1024 * 1024,
                    4,
                    true);
            storage = std::make_shared<spdlog::logger>(
                "GPFIX",
                std::move(sink));
            storage->set_pattern("%Y-%m-%d %H:%M:%S.%e [%l] %v");
            storage->set_level(spdlog::level::info);
            storage->flush_on(spdlog::level::info);
            return true;
        } catch (const std::exception& error) {
            char message[1024]{};
            std::snprintf(
                message,
                sizeof(message),
                "GPFIX logger initialization failed: %s\n",
                error.what());
            OutputDebugStringA(message);
            return false;
        } catch (...) {
            OutputDebugStringA("GPFIX logger initialization failed.\n");
            return false;
        }
    }

    spdlog::logger* get() noexcept
    {
        return loggerStorage().get();
    }
}
