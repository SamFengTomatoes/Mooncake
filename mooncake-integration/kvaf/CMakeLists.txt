# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.19)
project(mooncake_kvaf LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(KVAF_SOURCE
    ""
    CACHE PATH "KVAF 54b5fd0b SDK checkout")
option(MC_KVAF_RECEIVER "Build CPU receiver with URMA and TENT" OFF)
option(MC_KVAF_PRODUCER "Build NPU exporter with CANN" OFF)
if(NOT EXISTS "${KVAF_SOURCE}/runtime/src/cpu_pull_urma.h")
  message(FATAL_ERROR "Specify -DKVAF_SOURCE=/absolute/path/to/KVAF")
endif()
find_package(Threads REQUIRED)
set(tent "${CMAKE_CURRENT_SOURCE_DIR}/../../mooncake-transfer-engine/tent")
add_library(kvaf_headers INTERFACE)
target_include_directories(
  kvaf_headers
  INTERFACE "${KVAF_SOURCE}/common/include" "${KVAF_SOURCE}/runtime/include"
            "${KVAF_SOURCE}/runtime/src"
            "${KVAF_SOURCE}/access_operator/include" "${tent}/include")
if(MC_KVAF_RECEIVER)
  find_path(URMA_HEADERS urma_api.h HINTS "${KVAF_URMA_ROOT}/include" REQUIRED)
  find_library(URMA_LIB urma HINTS "${KVAF_URMA_ROOT}/lib64"
                                   "${KVAF_URMA_ROOT}/lib" REQUIRED)
  if(NOT IS_ABSOLUTE "${MC_TENT_LIBRARY}" OR NOT EXISTS "${MC_TENT_LIBRARY}")
    message(
      FATAL_ERROR "Pass -DMC_TENT_LIBRARY=/absolute/path/to/libtent_shared.so")
  endif()
  add_library(mooncake_kvaf STATIC
              endpoint.cpp "${KVAF_SOURCE}/runtime/src/cpu_pull_urma.cc")
  target_include_directories(mooncake_kvaf PUBLIC "${URMA_HEADERS}")
  target_link_libraries(
    mooncake_kvaf PUBLIC kvaf_headers "${URMA_LIB}" "${MC_TENT_LIBRARY}"
                         Threads::Threads ${CMAKE_DL_LIBS})
  add_executable(kvaf_receive receive.cpp)
  target_link_libraries(kvaf_receive PRIVATE mooncake_kvaf)
endif()
if(MC_KVAF_PRODUCER)
  find_path(ACL_HEADERS acl/acl.h HINTS "$ENV{ASCEND_HOME_PATH}/include"
                                        REQUIRED)
  find_library(ACL_LIB ascendcl HINTS "$ENV{ASCEND_HOME_PATH}/lib64" REQUIRED)
  add_executable(
    kvaf_export
    export.cpp
    "${KVAF_SOURCE}/access_operator/transports/direct_hccp/direct_hccp_session.cc"
  )
  target_include_directories(kvaf_export PRIVATE "${ACL_HEADERS}")
  target_link_libraries(kvaf_export PRIVATE kvaf_headers "${ACL_LIB}"
                                            Threads::Threads ${CMAKE_DL_LIBS})
endif()
include(CTest)
if(BUILD_TESTING)
  add_executable(kvaf_range_test "${tent}/tests/kvaf_plan_test.cpp")
  target_link_libraries(kvaf_range_test PRIVATE kvaf_headers)
  target_compile_options(kvaf_range_test PRIVATE -UNDEBUG)
  add_test(NAME kvaf_ranges COMMAND kvaf_range_test)
  add_executable(kvaf_endpoint_test tests/endpoint_test.cpp endpoint.cpp)
  target_include_directories(kvaf_endpoint_test PRIVATE tests/fake)
  target_link_libraries(kvaf_endpoint_test PRIVATE kvaf_headers)
  target_compile_options(kvaf_endpoint_test PRIVATE -UNDEBUG)
  add_test(NAME kvaf_endpoint COMMAND kvaf_endpoint_test)
  if(MC_TENT_LIBRARY)
    add_executable(kvaf_bridge_test tests/bridge_test.cpp)
    target_link_libraries(kvaf_bridge_test PRIVATE kvaf_headers
                                                   "${MC_TENT_LIBRARY}")
    target_compile_options(kvaf_bridge_test PRIVATE -UNDEBUG)
    add_test(NAME kvaf_tent_dispatch COMMAND kvaf_bridge_test)
  endif()
endif()
