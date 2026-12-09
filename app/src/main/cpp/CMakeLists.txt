cmake_minimum_required(VERSION 3.22.1)
project(nscm_native C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# libadrenotools (BSD-2-Clause), di-vendor tanpa perubahan di third_party/.
# Menghasilkan hook bersama: libhook_impl.so, libmain_hook.so, libfile_redirect_hook.so, libgsl_alloc_hook.so
set(ADRENOTOOLS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../../../../third_party/libadrenotools)
add_subdirectory(${ADRENOTOOLS_DIR} ${CMAKE_CURRENT_BINARY_DIR}/adrenotools)

add_library(nscm_vktest SHARED vk_jni.cpp vk_test_core.cpp)
target_include_directories(nscm_vktest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(nscm_vktest PRIVATE VK_NO_PROTOTYPES)
target_compile_options(nscm_vktest PRIVATE -Wall -Wextra -Wno-missing-field-initializers -fvisibility=hidden)
target_link_libraries(nscm_vktest adrenotools android log dl)
target_link_options(nscm_vktest PRIVATE "-Wl,--exclude-libs,ALL" "-Wl,-z,max-page-size=16384")
