# tests/CMakeLists.txt
# Unit test executable (C++) and registration with ctest.
# Integration tests are driven by tests/run_tests.py, not ctest.

cmake_minimum_required(VERSION 3.28)

enable_testing()

add_executable(nirqoba_unit_tests
  support/unit_test_main.cpp

  unit/test_harness_test.cpp
  unit/lexer_test.cpp
  unit/parser_test.cpp
  unit/cfg_test.cpp
  unit/cfg_semantics_test.cpp
  unit/sema_test.cpp
  unit/symbol_table_test.cpp
  unit/comptime_test.cpp
  unit/comptime_tir_test.cpp
  unit/diagnostics_test.cpp
  unit/nve_test.cpp
  unit/nve_policy_test.cpp
  unit/nve_security_warning_test.cpp
  unit/nve_runtime_test.cpp
  unit/nve_memory_test.cpp
  unit/nve_capability_test.cpp
  unit/nve_resource_test.cpp
  unit/nve_concurrency_test.cpp
  unit/nve_progress_test.cpp
  unit/nve_constant_time_test.cpp
  unit/nve_ffi_trust_test.cpp
  unit/nve_proof_test.cpp
  unit/nve_assurance_test.cpp
  unit/nve_mlir_metadata_test.cpp
  unit/nve_tv_test.cpp
  unit/gc_test.cpp
  unit/gc_representation_test.cpp
  unit/gc_representation_reuse_test.cpp
  unit/gc_lazy_publication_test.cpp
  unit/file_owned_text_test.cpp
  unit/array_allocator_test.cpp
  unit/type_metrics_test.cpp
  unit/gc_pacemaker_test.cpp
  unit/gc_representation_entrypoints_test.cpp
  unit/gc_representation_concurrency_test.cpp
  unit/gc_phase7_test.cpp
  unit/strategy_boundary_test.cpp
  unit/gc_root_contract_test.cpp
  unit/gc_thread_stress_test.cpp
  unit/gc_major_promotion_test.cpp
  unit/gc_premature_release_test.cpp
  unit/gc_publication_reachability_test.cpp
  unit/gc_trace_provenance_test.cpp
  unit/gc_page_reuse_test.cpp
  unit/gc_debug_test.cpp
  unit/gc_isolation_test.cpp
  unit/gc_slot_index_test.cpp
  unit/slot_index_test.cpp
  unit/cdmm_arena_test.cpp
  unit/cdmm_pool_test.cpp
  unit/cdmm_coexistence_test.cpp
  unit/cdmm_stress_test.cpp
  unit/cdmm_pool_release_test.cpp
  unit/alloc_hint_test.cpp
  unit/gc_planned_allocation_test.cpp
  unit/gc_inline_tlab_test.cpp
  unit/cdmm_layout_test.cpp
  unit/alloc_plan_property_test.cpp
  unit/sync_test.cpp
  unit/thread_test.cpp
  unit/atomic_test.cpp
  unit/future_test.cpp
  unit/cancel_test.cpp
  unit/event_test.cpp
  unit/timer_test.cpp
  unit/channel_test.cpp
  unit/async_sync_test.cpp
  unit/tir_test.cpp
  unit/lifetime_analysis_test.cpp
  unit/borrow_flow_test.cpp
  unit/cycle_analysis_test.cpp
  unit/ownership_test.cpp
  unit/nrq_dialect_test.cpp
  unit/mlir_pipeline_test.cpp
  unit/temporary_artifact_test.cpp
  unit/runtime_args_test.cpp
  unit/net_test.cpp
  unit/tls_runtime_test.cpp
  unit/crypto_runtime_test.cpp
  unit/audit_schema_test.cpp
  unit/audit_canonical_test.cpp
  unit/audit_storage_test.cpp
  unit/audit_runtime_test.cpp
  unit/audit_components_test.cpp
  unit/runtime_buffers_test.cpp
  unit/readonly_runtime_test.cpp
  unit/scheduler_test.cpp
  unit/resilience_deadline_test.cpp
  unit/resilience_cancel_scope_test.cpp
  unit/resilience_task_test.cpp
  unit/resilience_supervisor_test.cpp
  unit/resilience_admission_test.cpp
  unit/resilience_queue_test.cpp
  unit/resilience_recovery_test.cpp
  unit/cli_test.cpp
  unit/optimization_test.cpp
  unit/target_test.cpp
  unit/platform_test.cpp
  unit/platform_builtin_test.cpp
  unit/fs_dir_test.cpp
  unit/file_unicode_test.cpp
  unit/time_wallclock_test.cpp
  unit/unicode_test.cpp
  unit/sqlite_shim_test.cpp
  unit/image_shim_test.cpp
  unit/audio_shim_test.cpp
  unit/font_shim_test.cpp
  unit/allocator_test.cpp
  unit/mapping_test.cpp
  unit/file_test.cpp
  unit/io_test.cpp
  unit/env_test.cpp
  unit/fs_stream_test.cpp
  unit/fs_atomic_lock_test.cpp
  unit/fs_system_test.cpp
  unit/glob_test.cpp
  unit/process_test.cpp
  unit/isolation_test.cpp
  unit/platform_security_test.cpp
  unit/ipc_protocol_test.cpp
  unit/runtime_shutdown_test.cpp
  unit/input_lifecycle_test.cpp
  unit/input_terminal_test.cpp
  unit/input_window_test.cpp
  unit/input_edge_test.cpp
  unit/supply_chain_canonical_test.cpp
  unit/supply_chain_evidence_test.cpp
  unit/supply_chain_signature_test.cpp
  unit/supply_chain_lockfile_test.cpp
  unit/supply_chain_rollback_test.cpp
  unit/supply_chain_dependency_test.cpp
)

if(WIN32)
  target_sources(nirqoba_unit_tests PRIVATE unit/socket_test.cpp)
endif()

if(WIN32 AND EXISTS "${CMAKE_SOURCE_DIR}/windows_installer/src/installer_safety.h")
  target_sources(nirqoba_unit_tests PRIVATE unit/installer_safety_test.cpp)
  target_include_directories(nirqoba_unit_tests PRIVATE "${CMAKE_SOURCE_DIR}/windows_installer/src")
endif()

set_property(TARGET nirqoba_unit_tests PROPERTY CXX_STANDARD 20)
set_property(TARGET nirqoba_unit_tests PROPERTY CXX_STANDARD_REQUIRED ON)
nirqoba_set_target_warnings(nirqoba_unit_tests)

target_include_directories(nirqoba_unit_tests
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/support"
    "${CMAKE_SOURCE_DIR}/runtime/src"                # internal SlotIndex header
    "${CMAKE_SOURCE_DIR}/compiler/include"
    "${CMAKE_BINARY_DIR}/include"                    # generated Version.h
    "${CMAKE_BINARY_DIR}/compiler/include"           # TableGen .inc files
)

target_compile_definitions(nirqoba_unit_tests
  PRIVATE NIRQOBA_TEST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

if(MSVC)
  # Parser deep-nesting tests exercise the same recursive-descent stack budget
  # as the compiler executable.
  target_link_options(nirqoba_unit_tests PRIVATE "/STACK:33554432")
endif()

target_link_libraries(nirqoba_unit_tests
  PRIVATE
    nirqoba_compiler_lib
    nirqoba_dep_trust_kernel
    nirqoba_proof_kernel
    nirqoba_supply_chain_kernel
    nirqoba_tv_kernel
    nirqoba_tv_generator
    # The unit tests audit observation as well as behaviour, so they link the
    # development runtime. Its configuration definition is PUBLIC on that target,
    # so the test binary is compiled from the same macro the library was. The
    # production runtime is exercised end to end by tests/run_tests.py, which
    # builds programs without --debug-enabled.
    nirqoba_runtime_debug
    nirqoba_sqlite
    nirqoba_image
    nirqoba_audio
    nirqoba_font
)

# Register with ctest so `ctest --preset windows-msvc-dev` finds it.
add_test(
  NAME nirqoba_unit_tests
  COMMAND nirqoba_unit_tests
  WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
)

set_tests_properties(nirqoba_unit_tests PROPERTIES TIMEOUT 120)

# Explicit runtime capability behavior tests (S2). Kept in a separate
# executable because the runtime reads NIRQOBA_NVE_CAPABILITIES once per
# process and this binary sets its deployment capability snapshot in a static
# initializer before main. Runtime enforcement is currently qualified only on
# Windows x86_64.
if(WIN32)
  # Blocks without arguments so isolated-run revocation/expiry tests observe a
  # live child process tree.
  add_executable(nirqoba_isolation_sleeper
    unit/isolation_sleeper_helper.cpp
  )
  set_property(TARGET nirqoba_isolation_sleeper PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_isolation_sleeper PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_isolation_sleeper)

  # Reports whether a numeric handle value is present in the spawned process,
  # used to verify ProcessRunner restricts inherited handles.
  add_executable(nirqoba_handle_probe
    unit/handle_probe_helper.cpp
  )
  set_property(TARGET nirqoba_handle_probe PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_handle_probe PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_handle_probe)
  add_dependencies(nirqoba_unit_tests nirqoba_handle_probe)

  add_executable(nirqoba_capability_runtime_test
    support/unit_test_main.cpp
    unit/capability_runtime_behavior_test.cpp
  )
  set_property(TARGET nirqoba_capability_runtime_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_capability_runtime_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_capability_runtime_test)
  target_include_directories(nirqoba_capability_runtime_test
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/support"
  )
  if(MSVC)
    target_link_options(nirqoba_capability_runtime_test PRIVATE "/STACK:33554432")
  endif()
  target_link_libraries(nirqoba_capability_runtime_test
    PRIVATE
      nirqoba_runtime_debug
  )
  add_dependencies(nirqoba_capability_runtime_test nirqoba_isolation_sleeper)
  add_test(
    NAME nirqoba_capability_runtime_test
    COMMAND nirqoba_capability_runtime_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_capability_runtime_test PROPERTIES TIMEOUT 120)

  # S8 secure IPC runtime tests, isolated child helper and required-audit
  # fail-closed scenario. Windows x64 qualified; Linux mirror is source-only.
  add_executable(nirqoba_ipc_isolated_peer
    unit/ipc_isolated_peer_helper.cpp
  )
  set_property(TARGET nirqoba_ipc_isolated_peer PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_ipc_isolated_peer PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_ipc_isolated_peer)
  target_link_libraries(nirqoba_ipc_isolated_peer PRIVATE nirqoba_runtime_debug)

  add_executable(nirqoba_ipc_runtime_test
    support/unit_test_main.cpp
    unit/ipc_runtime_test.cpp
  )
  set_property(TARGET nirqoba_ipc_runtime_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_ipc_runtime_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_ipc_runtime_test)
  target_include_directories(nirqoba_ipc_runtime_test
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/support"
      "${CMAKE_SOURCE_DIR}/runtime/src"
  )
  if(MSVC)
    target_link_options(nirqoba_ipc_runtime_test PRIVATE "/STACK:33554432")
  endif()
  target_link_libraries(nirqoba_ipc_runtime_test PRIVATE nirqoba_runtime_debug)
  add_dependencies(nirqoba_ipc_runtime_test nirqoba_ipc_isolated_peer)
  add_test(
    NAME nirqoba_ipc_runtime_test
    COMMAND nirqoba_ipc_runtime_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_ipc_runtime_test PROPERTIES TIMEOUT 240)

  add_executable(nirqoba_ipc_audit_required_test
    unit/ipc_audit_required_test.cpp
  )
  set_property(TARGET nirqoba_ipc_audit_required_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_ipc_audit_required_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_ipc_audit_required_test)
  target_link_libraries(nirqoba_ipc_audit_required_test PRIVATE nirqoba_runtime_debug)
  add_test(
    NAME nirqoba_ipc_audit_required_test
    COMMAND nirqoba_ipc_audit_required_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_ipc_audit_required_test PROPERTIES TIMEOUT 60)
endif()

if(WIN32)
  add_executable(nirqoba_audit_env_test
    unit/audit_env_test.cpp
  )
  set_property(TARGET nirqoba_audit_env_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_audit_env_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_audit_env_test)
  target_link_libraries(nirqoba_audit_env_test
    PRIVATE
      nirqoba_runtime_debug
  )
  add_test(
    NAME nirqoba_audit_env_test
    COMMAND nirqoba_audit_env_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_audit_env_test PROPERTIES TIMEOUT 120)
endif()

# S9 resilience authority gate tests (capability, crypto key, IPC session,
# audit, secret and isolation) against live S2/S4/S5/S8 runtime state. Kept in
# a separate executable because this binary sets its own deployment capability
# snapshot in a static initializer before main. Windows x64 qualified; the
# runtime capability layer fails closed on Linux.
if(WIN32)
  add_executable(nirqoba_resilience_authority_test
    support/unit_test_main.cpp
    unit/resilience_authority_test.cpp
  )
  set_property(TARGET nirqoba_resilience_authority_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_resilience_authority_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_resilience_authority_test)
  target_include_directories(nirqoba_resilience_authority_test
    PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/support"
  )
  if(MSVC)
    target_link_options(nirqoba_resilience_authority_test PRIVATE "/STACK:33554432")
  endif()
  target_link_libraries(nirqoba_resilience_authority_test
    PRIVATE
      nirqoba_runtime_debug
  )
  add_test(
    NAME nirqoba_resilience_authority_test
    COMMAND nirqoba_resilience_authority_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_resilience_authority_test PROPERTIES TIMEOUT 240)
endif()

# End-to-end supply-chain CLI scenarios against the real compiler binary (S6).
# Scenarios run offline in a scratch directory under the system temp folder.
if(WIN32)
  add_executable(nirqoba_supply_chain_cli_test
    unit/supply_chain_cli_test.cpp
  )
  set_property(TARGET nirqoba_supply_chain_cli_test PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_supply_chain_cli_test PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_supply_chain_cli_test)
  target_include_directories(nirqoba_supply_chain_cli_test
    PRIVATE "${CMAKE_BINARY_DIR}/include")
  target_link_libraries(nirqoba_supply_chain_cli_test
    PRIVATE
      nirqoba_supply_chain_kernel
      nirqoba_dep_trust_kernel
      nirqoba_runtime_debug
  )
  add_dependencies(nirqoba_supply_chain_cli_test nirqoba)
  add_test(
    NAME nirqoba_supply_chain_cli_test
    COMMAND nirqoba_supply_chain_cli_test
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
  )
  set_tests_properties(nirqoba_supply_chain_cli_test PROPERTIES TIMEOUT 300)
endif()
