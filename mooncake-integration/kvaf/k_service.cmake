# SPDX-License-Identifier: Apache-2.0
# Optional SDK consumer. No K source is copied or patched. Only the original
# pool's factory call is redirected; the provider still has its original name.
if(NOT PROJECT_NAME STREQUAL "kvaf" OR NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL
                                       CMAKE_SOURCE_DIR)
  return()
endif()
if(CMAKE_VERSION VERSION_LESS 3.19)
  message(FATAL_ERROR "The optional K integration requires CMake 3.19")
endif()
function(mc_attach_k_worker)
  if(NOT TARGET kvaf_cpu_runtime
     OR NOT TARGET kvaf_cpu_service
     OR NOT KVAF_CPU_ENABLE_URMA)
    message(FATAL_ERROR "Enable KVAF remote CPU service with URMA")
  endif()
  if(NOT IS_ABSOLUTE "${MC_TENT_LIBRARY}" OR NOT EXISTS "${MC_TENT_LIBRARY}")
    message(FATAL_ERROR "MC_TENT_LIBRARY must name the built libtent_shared.so")
  endif()
  set(adapter "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
  set(pool
      "${CMAKE_SOURCE_DIR}/runtime/cpu_service/backends/urma_cpu_backend.cc")
  file(STRINGS "${pool}" factory
       REGEX "return offload::CreateBorrowedUrmaBackend[(]")
  if(NOT factory)
    message(FATAL_ERROR "Expected the KVAF 54b5fd0b borrowed DDR factory")
  endif()
  set_property(
    SOURCE "${pool}" TARGET_DIRECTORY kvaf_cpu_runtime
    APPEND
    PROPERTY COMPILE_DEFINITIONS
             CreateBorrowedUrmaBackend=CreateMooncakeUrmaBackend)
  target_sources(kvaf_cpu_runtime PRIVATE "${adapter}/endpoint.cpp")
  target_include_directories(
    kvaf_cpu_runtime
    PRIVATE "${adapter}/../../mooncake-transfer-engine/tent/include")
  target_link_libraries(kvaf_cpu_service PRIVATE "${MC_TENT_LIBRARY}")
endfunction()
cmake_language(DEFER CALL mc_attach_k_worker)
