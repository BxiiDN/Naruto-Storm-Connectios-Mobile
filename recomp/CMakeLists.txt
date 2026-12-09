# NarutoStorm CM — static recompiler (host tool) + runtime native.
#
#   Host (Linux/WSL):  cmake -S recomp -B build-recomp && cmake --build build-recomp -j2
#   Android arm64:     dikompilasi lewat app/src/main/cpp (runtime saja, tanpa tool).
cmake_minimum_required(VERSION 3.18)
project(nscm_recomp C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(NSCM_THIRD_PARTY ${CMAKE_CURRENT_SOURCE_DIR}/../third_party)

option(NSCM_BUILD_TOOL "Bangun nscm-recomp (butuh Zydis)" ON)

# ----------------------------------------------------------------- runtime
add_library(nscm_runtime STATIC
    runtime/src/rt_core.c
    runtime/src/loader.c
    runtime/src/vfs.c
    runtime/src/win32_kernel32.c
)
target_include_directories(nscm_runtime PUBLIC runtime/include)
target_compile_options(nscm_runtime PRIVATE -Wall -Wextra -Wno-unused-parameter)
if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
    target_compile_options(nscm_runtime PUBLIC -mcx16)
endif()

# -------------------------------------------------------------------- tool
if (NSCM_BUILD_TOOL)
    file(GLOB ZYCORE_SRC ${NSCM_THIRD_PARTY}/zycore/src/*.c ${NSCM_THIRD_PARTY}/zycore/src/API/*.c)
    file(GLOB ZYDIS_SRC ${NSCM_THIRD_PARTY}/zydis/src/*.c)
    add_library(nscm_zydis STATIC ${ZYCORE_SRC} ${ZYDIS_SRC})
    target_include_directories(nscm_zydis
        PUBLIC ${NSCM_THIRD_PARTY}/zydis/include ${NSCM_THIRD_PARTY}/zycore/include
        PRIVATE ${NSCM_THIRD_PARTY}/zydis/src)
    target_compile_definitions(nscm_zydis PUBLIC ZYDIS_STATIC_BUILD ZYCORE_STATIC_BUILD ZYDIS_DISABLE_ENCODER)

    add_executable(nscm-recomp tool/recomp.cpp)
    target_link_libraries(nscm-recomp PRIVATE nscm_zydis)
    target_compile_options(nscm-recomp PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
