// runtime/src/system_windows.cpp
// Windows x64 implementation of System, Time, GC, and Memory Allocation functions for Nirqoba Phases 6.5-6.7 using Win32 API.

#ifndef _WIN32
#  error "system_windows.cpp is the Windows-only runtime system implementation."
#endif

#include "nirqoba/runtime/system.h"
#include "nirqoba/runtime/io.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <dxgi1_4.h>
// K32GetProcessMemoryInfo is exported by kernel32 on supported Windows
// versions, so process working-set reporting needs no extra import library.
#include <psapi.h>
#include <intrin.h>
#include <cstdlib>


extern "C" {

// A cycle counter for measurement: milliseconds are too coarse to compare
// cache-resident scans, and cycles remove both the clock resolution and the
// per-call overhead from the ratio.
int64_t nrq_time_cycles(void) {
  return static_cast<int64_t>(__rdtsc());
}

int64_t nrq_time_now_ms(void) {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);

    // Combine high and low parts into a 64-bit integer (100-ns intervals since Jan 1, 1601).
    ULARGE_INTEGER uli;
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;

    // Difference between Windows epoch (1601) and Unix epoch (1970) in 100-nanosecond units:
    // 116444736000000000ULL
    const unsigned __int64 kEpochDiff = 116444736000000000ULL;
    if (uli.QuadPart < kEpochDiff) return 0;

    unsigned __int64 unix_100ns = uli.QuadPart - kEpochDiff;
    // 10,000 intervals of 100ns = 1 millisecond.
    return static_cast<int64_t>(unix_100ns / 10000ULL);
}

static int64_t qpc_monotonic_scaled(uint64_t scale) {
    static const uint64_t freq = []() -> uint64_t {
        LARGE_INTEGER f{};
        if (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0) return 1;
        return static_cast<uint64_t>(f.QuadPart);
    }();
    LARGE_INTEGER counter{};
    if (!QueryPerformanceCounter(&counter) || counter.QuadPart < 0) return 0;
    const uint64_t ticks = static_cast<uint64_t>(counter.QuadPart);
    const uint64_t whole = ticks / freq;
    const uint64_t rem = ticks % freq;
    return static_cast<int64_t>(whole * scale + (rem * scale) / freq);
}

int64_t nrq_time_now_us(void) {
    return qpc_monotonic_scaled(1000000ULL);
}

int64_t nrq_time_now_ns(void) {
    return qpc_monotonic_scaled(1000000000ULL);
}

// The CRT owns the environment block, so the pointer is valid for the life of the
// process unless the program itself rewrites the environment; the language only
// reads it, which is why the result is a borrowed `string` and never released.
const char* nrq_env_get(const char* name) {
    if (!name) return nullptr;
    return std::getenv(name);
}

int32_t nrq_system_cpu_count(void) {
    SYSTEM_INFO system_info{};
    GetSystemInfo(&system_info);
    return static_cast<int32_t>(system_info.dwNumberOfProcessors);
}

uint32_t nrq_system_thread_count(void) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    uint32_t count = 0;
    const DWORD process_id = GetCurrentProcessId();
    if (Thread32First(snapshot, &entry)) {
        do {
            if (entry.th32OwnerProcessID == process_id) ++count;
        } while (Thread32Next(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return count;
}

uint64_t nrq_system_cpu_features(void) {
    uint64_t features = 0;
    if (IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE)) features |= 1ull << 0;
#ifdef PF_AVX_INSTRUCTIONS_AVAILABLE
    if (IsProcessorFeaturePresent(PF_AVX_INSTRUCTIONS_AVAILABLE)) features |= 1ull << 1;
#endif
#ifdef PF_AVX2_INSTRUCTIONS_AVAILABLE
    if (IsProcessorFeaturePresent(PF_AVX2_INSTRUCTIONS_AVAILABLE)) features |= 1ull << 2;
#endif
    return features;
}

uint64_t nrq_system_total_bytes(void) {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) return 0;
    return static_cast<uint64_t>(status.ullTotalPhys);
}

static uint64_t query_device_memory(bool query_usage) {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),
                                  reinterpret_cast<void**>(&factory))))
        return 0;

    uint64_t total = 0;
    for (UINT index = 0;; ++index) {
        IDXGIAdapter1* adapter = nullptr;
        const HRESULT enumeration = factory->EnumAdapters1(index, &adapter);
        if (enumeration == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(enumeration)) continue;

        DXGI_ADAPTER_DESC1 description{};
        if (SUCCEEDED(adapter->GetDesc1(&description)) &&
            !(description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            if (query_usage) {
                IDXGIAdapter3* adapter3 = nullptr;
                if (SUCCEEDED(adapter->QueryInterface(
                        __uuidof(IDXGIAdapter3),
                        reinterpret_cast<void**>(&adapter3)))) {
                    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
                    if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(
                            0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
                        const uint64_t usage = info.CurrentUsage;
                        total = usage > UINT64_MAX - total
                                    ? UINT64_MAX : total + usage;
                    }
                    adapter3->Release();
                }
            } else {
                const uint64_t dedicated =
                    static_cast<uint64_t>(description.DedicatedVideoMemory);
                total = dedicated > UINT64_MAX - total
                            ? UINT64_MAX : total + dedicated;
            }
        }
        adapter->Release();
    }
    factory->Release();
    return total;
}

uint64_t nrq_system_device_memory_total_bytes(void) {
    return query_device_memory(false);
}

uint64_t nrq_system_device_memory_used_bytes(void) {
    return query_device_memory(true);
}

uint64_t nrq_system_used_bytes(void) {
    PROCESS_MEMORY_COUNTERS counters{};
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return 0;
    return static_cast<uint64_t>(counters.WorkingSetSize);
}

void nrq_system_exit(int32_t exit_code) {
    // system.exit is a normal termination request, not an abnormal crash. Retire
    // native resources without waiting for a lock held by another thread; the OS
    // reclaims anything still busy. No language code runs after this point, so
    // borrowed process-lifetime strings remain valid until ExitProcess.
    nrq_runtime_shutdown_for_exit();
    ExitProcess(static_cast<UINT>(exit_code));
}

}  // extern "C"
