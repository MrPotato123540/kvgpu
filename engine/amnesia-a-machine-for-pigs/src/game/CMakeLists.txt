# Copyright © 2027 kvgpu contributors
# GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
project(AmnesiaAMFP)

file(GLOB amfp_sources CONFIGURE_DEPENDS *.cpp *.h)
# Left over from The Dark Descent. The original build leaves them out too.
list(FILTER amfp_sources EXCLUDE REGEX "/(LuxInsanityHandler|LuxProp_OilBarrel)\\.cpp$")
set(common ${CMAKE_CURRENT_SOURCE_DIR}/../../../game-common)

add_executable(AmnesiaAMFP ${amfp_sources} ${common}/LuxBench.cpp)
target_include_directories(AmnesiaAMFP PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${common})
target_compile_definitions(AmnesiaAMFP PRIVATE USE_GAMEPAD)
target_link_libraries(AmnesiaAMFP HPL2)
set_target_properties(AmnesiaAMFP PROPERTIES OUTPUT_NAME "amnesia-a-machine-for-pigs" SUFFIX "")
if(LINUX)
    target_compile_definitions(AmnesiaAMFP PRIVATE LINUX)
endif()
