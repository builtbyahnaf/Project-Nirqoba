# Runtime static libraries
#
# Provides the C ABI symbols that the compiler emits calls to:
#   nrq_print_string, nrq_runtime_init, nrq_runtime_shutdown,
#   nrq_runtime_fatal, nrq_runtime_version, nrq_print_*, nrq_pow_*, nrq_gc_*.
#
# This library intentionally avoids the C runtime stdio layer (printf, puts)
# so the boundary remains replaceable when the GC is introduced in Phase 6.5.
# The implementation uses Win32 WriteFile directly on Windows.
#
# The same sources are built twice:
#
#   nirqoba_runtime        production path (default)
#   nirqoba_runtime_debug  development path (selected by --debug-enabled)
#
# Only observation differs between them; see src/runtime_config.h for the exact
# contract. The debug library carries the event stream, allocation-site tags,
# root-stack snapshots and the telemetry counters that the production build
# compiles out. Neither configuration changes collection semantics, and neither
# drops a memory-safety check.
#
# Non-Windows compilation fails with a compile-time #error naming the
# platform milestone, which is intentional: there is no silent stub.

cmake_minimum_required(VERSION 3.28)

# The GC hot path is a chain of tiny accessors: relaxed atomic loads and stores
# over the per-mutator state, the address helpers behind them, and the slot-index
# probes. MSVC's RelWithDebInfo configuration compiles with /Ob1, which only
# inlines functions it is told about explicitly, so at that setting each of those
# accessors stayed an out-of-line call into the C++ library and a single rooted
# allocation paid several of them. This directory - the runtime libraries, not
# the project - uses the full inliner in that configuration too. Optimization
# level and debug information are unchanged, the development runtime keeps every
# check and diagnostic, and Release already built with /Ob2; MinSizeRel keeps its
# size-oriented /Ob1 on purpose.
if(MSVC)
  string(REPLACE "/Ob1" "/Ob2" NIRQOBA_RUNTIME_RELWITHDEBINFO_FLAGS
                 "${CMAKE_CXX_FLAGS_RELWITHDEBINFO}")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "${NIRQOBA_RUNTIME_RELWITHDEBINFO_FLAGS}")
endif()

if(WIN32)
  set(NIRQOBA_RUNTIME_SOURCES
    src/io_windows.cpp
    src/runtime_buffers.cpp
    src/runtime_buffers.h
    src/runtime_shutdown.h
    src/fatal_windows.cpp
    src/nve_runtime.cpp
    src/capability_runtime.cpp
    src/crypto_runtime.cpp
    src/crypto_windows.cpp
    src/audit_runtime.cpp
    src/audit_schema.cpp
    src/audit_storage.h
    src/audit_storage_windows.cpp
    src/runtime_version.cpp
    src/runtime_config.h
    src/win32_utf.h
    src/runtime_abi.cpp
    src/math.cpp
    src/file_windows.cpp
    src/fs.cpp
    src/glob_windows.cpp
    src/process_windows.cpp
    src/isolation_common.cpp
    src/platform_security_internal.h
    src/platform_security_common.cpp
    src/platform_security_windows.cpp
    src/platform_security_file_windows.cpp
    src/ipc_protocol.cpp
    src/ipc_runtime.cpp
    src/ipc_transport_windows.cpp
    src/time.cpp
    src/unicode.cpp
    src/unicode_tables.inc
    src/string_windows.cpp
    src/array.cpp
    src/readonly.cpp
    src/ffi.cpp
    src/sync.cpp
    src/thread.cpp
    src/atomic.cpp
    src/scheduler.cpp
    src/resilience_deadline.cpp
    src/resilience_cancel.cpp
    src/resilience_recovery.cpp
    src/resilience_queue.cpp
    src/resilience_admission.cpp
    src/resilience_supervisor.cpp
    src/resilience_task.cpp
    src/channel.cpp
    src/async_sync.cpp
    src/future.cpp
    src/cancel.cpp
    src/cancel_signal.h
    src/cancel_signal_windows.cpp
    src/event_windows.cpp
    src/input_internal.h
    src/input_common.cpp
    src/input_terminal.cpp
    src/input_console_windows.cpp
    src/input_window_windows.cpp
    src/timer.cpp
    src/socket_windows.cpp
    src/gc.cpp
    src/gc_debug.cpp
    src/gc_debug_internal.h
    src/slot_index.h
    src/system_windows.cpp
    src/env_windows.cpp
    src/args_windows.cpp
    src/allocator_windows.cpp
    src/alloc_hint.cpp
    src/mapping_windows.cpp
  )
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  find_package(Threads REQUIRED)
  find_package(OpenSSL REQUIRED)
  set(NIRQOBA_RUNTIME_SOURCES
    # Linux POSIX platform layer
    src/posix_errno_win32.h
    src/posix_errno_win32.cpp
    src/win32_errors_linux.h
    src/string_linux.cpp
    src/sync.cpp
    src/thread.cpp
    src/atomic.cpp
    src/allocator_linux.cpp
    src/runtime_buffers.h
    src/runtime_buffers_linux.cpp
    src/gc_linux.cpp
    src/fatal_linux.cpp
    src/nve_runtime.cpp
    src/capability_runtime.cpp
    src/crypto_runtime.cpp
    src/crypto_linux.cpp
    src/audit_runtime.cpp
    src/audit_schema.cpp
    src/audit_storage.h
    src/audit_storage_linux.cpp
    src/time_linux.cpp
    src/unicode.cpp
    src/unicode_tables.inc
    src/io_linux.cpp
    src/env_linux.cpp
    src/args_linux.cpp
    src/mapping_linux.cpp
    src/system_linux.cpp
    src/file_linux.cpp
    src/glob_linux.cpp
    src/process_linux.cpp
    src/isolation_common.cpp
    src/platform_security_unsupported.cpp
    src/ipc_protocol.cpp
    src/ipc_runtime.cpp
    src/ipc_transport_linux.cpp
    src/dns_deadline.h
    src/dns_deadline.cpp
    src/net_linux.cpp
    src/tls_openssl.cpp
    src/fs_linux.cpp
    src/gc_debug_linux.cpp
    src/gc_debug_internal.h
    src/slot_index.h
    src/runtime_shutdown.h
    src/runtime_config.h
    # Portable sources shared with the Windows runtime
    src/runtime_version.cpp
    src/runtime_abi.cpp
    src/math.cpp
    src/array.cpp
    src/readonly.cpp
    src/ffi.cpp
    src/scheduler.cpp
    src/resilience_deadline.cpp
    src/resilience_cancel.cpp
    src/resilience_recovery.cpp
    src/resilience_queue.cpp
    src/resilience_admission.cpp
    src/resilience_supervisor.cpp
    src/resilience_task.cpp
    src/channel.cpp
    src/async_sync.cpp
    src/future.cpp
    src/cancel.cpp
    src/cancel_signal.h
    src/cancel_signal_linux.cpp
    src/event_linux.cpp
    src/input_internal.h
    src/input_common.cpp
    src/input_terminal.cpp
    src/input_linux.cpp
    src/timer.cpp
    src/alloc_hint.cpp
  )
else()
  message(FATAL_ERROR
    "Unsupported target platform '${CMAKE_SYSTEM_NAME}' for nirqoba_runtime "
    "(supported: Windows, Linux)")
endif()

# Configures one runtime target from the shared source list. `debug` selects the
# development configuration; nothing else differs, so a change to the runtime
# cannot land in one path without being visible in the other.
function(nirqoba_add_runtime_target target)
  cmake_parse_arguments(ARG "DEBUG" "" "" ${ARGN})
  add_library(${target} STATIC ${NIRQOBA_RUNTIME_SOURCES})
  set_property(TARGET ${target} PROPERTY CXX_STANDARD 20)
  set_property(TARGET ${target} PROPERTY CXX_STANDARD_REQUIRED ON)
  target_include_directories(${target}
    PUBLIC
      "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/src"
  )
  # PUBLIC, so the definition travels with the library: anything that links this
  # target sees the same configuration the target's own objects were compiled
  # with, and there is no second place to keep in step. The production target
  # states 0 rather than relying on the macro being absent, so a consumer that
  # includes a runtime header always gets an answer.
  if(ARG_DEBUG)
    target_compile_definitions(${target} PUBLIC NRQ_RUNTIME_DEBUG_ENABLED=1)
  else()
    target_compile_definitions(${target} PUBLIC NRQ_RUNTIME_DEBUG_ENABLED=0)
  endif()
  nirqoba_set_target_warnings(${target})
  if(WIN32)
    # Winsock for sockets/DNS, Crypt32 for certificate-chain verification,
    # Secur32 for Schannel TLS credentials/handshakes, and User32 for the
    # ScreenToClient conversion used by the window mouse-wheel decoder.
    target_link_libraries(${target} PUBLIC advapi32 dxgi ws2_32 crypt32 secur32 user32 bcrypt)
  else()
    set_property(TARGET ${target} PROPERTY POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(${target} PUBLIC
      Threads::Threads ${CMAKE_DL_LIBS} m OpenSSL::SSL OpenSSL::Crypto)
  endif()
  set_target_properties(${target} PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
  )
endfunction()

nirqoba_add_runtime_target(nirqoba_runtime)
nirqoba_add_runtime_target(nirqoba_runtime_debug DEBUG)

# ---------------------------------------------------------------------------
# Opt-in static libraries (zero bloat in base nirqoba_runtime)
# ---------------------------------------------------------------------------
# Third-party C libraries are compiled into separate static archives beside
# nirqoba_runtime.lib and are pulled in only when a project declares the
# corresponding package in Nirqoba.toml (`[build] link_libs`).

add_library(nirqoba_sqlite STATIC
  "${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c"
  src/sqlite_shim.cpp
)
set_property(TARGET nirqoba_sqlite PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_sqlite PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nirqoba_sqlite
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/sqlite"
)
target_compile_definitions(nirqoba_sqlite PRIVATE
  SQLITE_THREADSAFE=1
  SQLITE_ENABLE_FTS5
  SQLITE_ENABLE_JSON1
  SQLITE_DQS=0
)
if(MSVC)
  set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c"
    PROPERTIES COMPILE_OPTIONS "/w"
  )
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c"
    PROPERTIES COMPILE_OPTIONS "-w"
  )
endif()
if(NOT WIN32)
  set_property(TARGET nirqoba_sqlite PROPERTY POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(nirqoba_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
set_target_properties(nirqoba_sqlite PROPERTIES
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

add_library(nirqoba_image STATIC
  src/image_shim.cpp
)
set_property(TARGET nirqoba_image PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_image PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_image PROPERTY POSITION_INDEPENDENT_CODE ON)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(
      src/image_shim.cpp
      PROPERTIES COMPILE_OPTIONS "-w"
    )
  endif()
endif()
target_include_directories(nirqoba_image
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/stb"
)
set_target_properties(nirqoba_image PROPERTIES
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

add_library(nirqoba_audio STATIC
  src/audio_shim.cpp
)
set_property(TARGET nirqoba_audio PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_audio PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nirqoba_audio
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/miniaudio"
)
if(WIN32)
  target_link_libraries(nirqoba_audio PUBLIC ole32 winmm)
else()
  set_property(TARGET nirqoba_audio PROPERTY POSITION_INDEPENDENT_CODE ON)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(
      src/audio_shim.cpp
      PROPERTIES COMPILE_OPTIONS "-w"
    )
  endif()
  target_link_libraries(nirqoba_audio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()
set_target_properties(nirqoba_audio PROPERTIES
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

add_library(nirqoba_font STATIC
  src/font_shim.cpp
)
set_property(TARGET nirqoba_font PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_font PROPERTY CXX_STANDARD_REQUIRED ON)
if(NOT WIN32)
  set_property(TARGET nirqoba_font PROPERTY POSITION_INDEPENDENT_CODE ON)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(
      src/font_shim.cpp
      PROPERTIES COMPILE_OPTIONS "-w"
    )
  endif()
  target_link_libraries(nirqoba_font PUBLIC m)
endif()
target_include_directories(nirqoba_font
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_SOURCE_DIR}/third_party/stb"
)
set_target_properties(nirqoba_font PROPERTIES
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# ---------------------------------------------------------------------------
# PGO profile runtime (compiler-rt, Apache-2.0 WITH LLVM-exception)
# ---------------------------------------------------------------------------
# The pinned LLVM SDK ships compiler headers and libraries but not compiler-rt,
# and a distribution's clang runtime can be built for a different raw profile
# version than the instrumentation LLVM 23 emits (a mismatch makes the runtime
# reject the counters and write an empty default.profraw). Build the matching
# runtime from the vendored compiler-rt sources so --pgo-generate and
# --pgo-use always agree on the raw profile format.

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Windows")
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64|ARM64)")
    set(NIRQOBA_PGO_PROFILE_ARCH "aarch64")
  else()
    set(NIRQOBA_PGO_PROFILE_ARCH "x86_64")
  endif()
  set(NIRQOBA_PGO_PROFILE_ROOT
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/compiler-rt")
  set(NIRQOBA_PGO_PROFILE_COMMON_SOURCES
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfiling.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingInternal.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingBuffer.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingMerge.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingMergeFile.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingNameVar.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingVersionVar.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingWriter.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingFile.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingRuntime.cpp"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingUtil.c"
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingValue.c"
  )
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(NIRQOBA_PGO_PROFILE_PLATFORM_SOURCES
      "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingPlatformLinux.c")
    set(NIRQOBA_PGO_PROFILE_DEFINITIONS
      COMPILER_RT_HAS_ATOMICS=1
      COMPILER_RT_HAS_FCNTL_LCK=1
      COMPILER_RT_HAS_FLOCK=1
      COMPILER_RT_HAS_UNAME=1
    )
  else()
    # Windows uses section-boundary sentinels and an mmap/flock shim rather
    # than the ELF linker-defined start/stop symbols.
    set(NIRQOBA_PGO_PROFILE_PLATFORM_SOURCES
      "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/InstrProfilingPlatformWindows.c"
      "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile/WindowsMMap.c"
    )
    set(NIRQOBA_PGO_PROFILE_DEFINITIONS
      COMPILER_RT_HAS_ATOMICS=1
      _CRT_SECURE_NO_WARNINGS=1
    )
  endif()
  add_library(nirqoba_pgo_profile_runtime STATIC
    ${NIRQOBA_PGO_PROFILE_COMMON_SOURCES}
    ${NIRQOBA_PGO_PROFILE_PLATFORM_SOURCES}
  )
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set_property(TARGET nirqoba_pgo_profile_runtime
      PROPERTY POSITION_INDEPENDENT_CODE ON)
  endif()
  if(MSVC)
    # compiler-rt's profile runtime is built against the static CRT so the
    # archive does not depend on a particular UCRT import library.
    set_property(TARGET nirqoba_pgo_profile_runtime
      PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded")
  endif()
  target_compile_definitions(nirqoba_pgo_profile_runtime PRIVATE
    ${NIRQOBA_PGO_PROFILE_DEFINITIONS}
  )
  target_include_directories(nirqoba_pgo_profile_runtime PRIVATE
    "${NIRQOBA_PGO_PROFILE_ROOT}/lib/profile"
    "${NIRQOBA_PGO_PROFILE_ROOT}/include"
  )
  if(MSVC)
    target_compile_options(nirqoba_pgo_profile_runtime PRIVATE /w)
  elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(nirqoba_pgo_profile_runtime PRIVATE -w)
  endif()
  set_target_properties(nirqoba_pgo_profile_runtime PROPERTIES
    OUTPUT_NAME "clang_rt.profile-${NIRQOBA_PGO_PROFILE_ARCH}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
  )
endif()
