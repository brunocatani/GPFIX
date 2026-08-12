#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOMMNOSOUND
#define UNICODE
#define _UNICODE

#include <F4SE/F4SE.h>
#include <REL/Relocation.h>

#include <Windows.h>
#include <ShlObj.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include <MinHook.h>
#include <spdlog/spdlog.h>
