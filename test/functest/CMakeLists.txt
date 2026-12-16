# Copyright (c) 2026 Huawei Technologies Co., Ltd. All Rights Reserved.
#
# KUPL is licensed under Mulan PSL v2.
# You can use this software according to the terms and conditions of the Mulan PSL v2.
# You may obtain a copy of Mulan PSL v2 at:
#        http://license.coscl.org.cn/MulanPSL2
# THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND, EITHER EXPRESS OR IMPLIED,
# INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT, MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
# See the Mulan PSL v2 for more details.

cmake_minimum_required(VERSION 3.14)

project(kupl_test VERSION 1.0.0)

set(KUPL_INSTALL_BIN_PATH ${CMAKE_INSTALL_PREFIX}/bin)
set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/lib")
include_directories(${CMAKE_INSTALL_PREFIX}/include)
link_directories(${CMAKE_INSTALL_PREFIX}/lib)

# Search both LIBRARY_PATH and LD_LIBRARY_PATH for GTestConfig.cmake.
set(KUPL_GTEST_HINTS "")
foreach(_env_var LIBRARY_PATH LD_LIBRARY_PATH)
    if(DEFINED ENV{${_env_var}})
        string(REPLACE ":" ";" _env_paths "$ENV{${_env_var}}")
        list(APPEND KUPL_GTEST_HINTS ${_env_paths})
    endif()
endforeach()
list(REMOVE_DUPLICATES KUPL_GTEST_HINTS)

find_path(GTest_DIR
    NAMES GTestConfig.cmake
    HINTS ${KUPL_GTEST_HINTS}
    PATH_SUFFIXES cmake/GTest lib/cmake/GTest lib64/cmake/GTest
)
find_package(GTest CONFIG)

if("${GTest_FOUND}")
    set(GTEST_LIB "GTest::gtest")
    message(STATUS "Found GTest: TRUE")
    get_target_property(_gtest_inc GTest::gtest INTERFACE_INCLUDE_DIRECTORIES)
    get_target_property(_gtest_lib GTest::gtest IMPORTED_LOCATION_NOCONFIG)
    message(STATUS "GTest config dir: ${GTest_DIR}")
    message(STATUS "GTest include: ${_gtest_inc}")
    message(STATUS "GTest lib: ${_gtest_lib}")
else()
    set(GTEST_LIB "gtest")
endif()

if("${CMAKE_CXX_COMPILER_ID}" STREQUAL "GNU")
    set(COV_LIB "gcov")
endif()

if(CMAKE_BUILD_TYPE MATCHES "Debug")
    add_compile_options(-O0 -g -gdwarf-4)
    message("-- Caution : using debug mode, performance is bad, just for develop")
endif()

add_subdirectory(omp)
add_subdirectory(pthread)
add_subdirectory(shm)
add_subdirectory(init)
if(ENABLE_KUPL_MMA)
    message("-- DT/UT enable kupl mma")
    add_subdirectory(mma)
endif()
