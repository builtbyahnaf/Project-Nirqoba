if(WIN32)
  add_executable(nirqoba_audit_bench benchmark.cpp)
  set_property(TARGET nirqoba_audit_bench PROPERTY CXX_STANDARD 20)
  set_property(TARGET nirqoba_audit_bench PROPERTY CXX_STANDARD_REQUIRED ON)
  nirqoba_set_target_warnings(nirqoba_audit_bench)
  target_include_directories(nirqoba_audit_bench
    PRIVATE "${CMAKE_SOURCE_DIR}/runtime/src"
  )
  target_link_libraries(nirqoba_audit_bench PRIVATE nirqoba_runtime)
endif()
