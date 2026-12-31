# SPDX-License-Identifier: Apache-2.0
# The software side of the GPU: models, libkvgpu and their tests. The engine
# has its own build in engine/ and pulls this in as a subdirectory.
cmake_minimum_required(VERSION 3.18)
project(kvgpu CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(kvgpu STATIC model/gpu.cpp model/kvmodel.cpp model/refgpu.cpp libkvgpu/kvgpu.cpp libkvgpu/effects.cpp
  libkvgpu/backend_model.cpp)
target_include_directories(kvgpu PUBLIC libkvgpu spec/gen)
# The models rely on exact IEEE behaviour.
target_compile_options(kvgpu PRIVATE -ffp-contract=off)

# The board, through the driver in kernel/.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  target_sources(kvgpu PRIVATE libkvgpu/backend_drm.cpp libkvgpu/screen.cpp)
  target_compile_definitions(kvgpu PRIVATE KVGPU_WITH_DRM)
  find_package(Threads REQUIRED)
  target_link_libraries(kvgpu PUBLIC Threads::Threads)
endif()

# The RTL in simulation as one more backend, "verilator".
option(KVGPU_VERILATOR "Translate rtl/ with Verilator and offer it as a backend" OFF)
if(KVGPU_VERILATOR)
  find_package(verilator 5.030 REQUIRED HINTS $ENV{VERILATOR_ROOT})
  file(GLOB KVGPU_RTL CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/rtl/kv_*.sv)
  list(FILTER KVGPU_RTL EXCLUDE REGEX "_pkg\\.sv$")
  set(KVGPU_RTL_PACKAGES rtl/kvgpu_pkg.sv rtl/kv_fp_pkg.sv rtl/kv_types_pkg.sv rtl/kv_mini_pkg.sv)
  list(TRANSFORM KVGPU_RTL_PACKAGES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)
  target_sources(kvgpu PRIVATE tb/rtl_gpu.cpp)
  target_compile_definitions(kvgpu PRIVATE KVGPU_WITH_VERILATOR)
  verilate(kvgpu TOP_MODULE kvgpu_top PREFIX Vkvgpu_top VERILATOR_ARGS -O3 ${CMAKE_CURRENT_SOURCE_DIR}/rtl/lint.vlt
    SOURCES ${KVGPU_RTL_PACKAGES} ${KVGPU_RTL} rtl/kvgpu_top.sv)
else()
  target_compile_options(kvgpu PRIVATE -Wall -Wextra) # not for generated code
endif()

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  add_library(kvgpu_scenes STATIC libkvgpu/tests/scenes.cpp)
  target_link_libraries(kvgpu_scenes PUBLIC kvgpu)
  target_compile_options(kvgpu_scenes PRIVATE -Wall -Wextra)
  add_executable(kvgpu-selftest libkvgpu/tests/selftest.cpp)
  target_link_libraries(kvgpu-selftest kvgpu_scenes)
  target_compile_options(kvgpu-selftest PRIVATE -Wall -Wextra)

  include(GNUInstallDirs)
  install(TARGETS kvgpu kvgpu-selftest ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES libkvgpu/kvgpu.h libkvgpu/effects.h libkvgpu/screen.h spec/gen/kvgpu_regs.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/kvgpu)
endif()

option(KVGPU_TESTS "Build the tests" ON)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND KVGPU_TESTS)
  enable_testing()
  add_executable(fp_test model/tests/fp_test.cpp)
  add_executable(model_test libkvgpu/tests/model_test.cpp)
  target_link_libraries(model_test kvgpu_scenes)
  add_executable(unit_test libkvgpu/tests/unit_test.cpp)
  target_link_libraries(unit_test kvgpu_scenes)
  add_executable(effects_test libkvgpu/tests/effects_test.cpp)
  target_link_libraries(effects_test kvgpu)
  add_test(NAME fp COMMAND fp_test)
  add_test(NAME selftest COMMAND kvgpu-selftest --all --backend model)
  # The double precision reference differs in some pixels, which it must notice.
  add_test(NAME selftest_differences COMMAND kvgpu-selftest --all --backend ref --out kvgpu-report-ref)
  set_tests_properties(selftest_differences PROPERTIES WILL_FAIL TRUE)
  add_test(NAME effects COMMAND effects_test)
  add_test(NAME unit COMMAND unit_test)
  add_test(NAME model COMMAND model_test)

  # The driver's check of command lists, against the model.
  enable_language(C)
  add_executable(check_fuzz kernel/tests/check_fuzz.cpp kernel/kvgpu_check.c)
  target_link_libraries(check_fuzz kvgpu)
  target_compile_options(check_fuzz PRIVATE -Wall -Wextra)
  add_test(NAME driver_check COMMAND check_fuzz 100000)

  # The same model with adjustable widths, see docs/SPEC.md.
  add_executable(precision_study model/tests/precision_study.cpp model/gpu.cpp model/kvmodel.cpp model/refgpu.cpp
    libkvgpu/kvgpu.cpp libkvgpu/effects.cpp libkvgpu/backend_model.cpp libkvgpu/tests/scenes.cpp)
  target_compile_definitions(precision_study PRIVATE KVGPU_PRECISION_STUDY)
endif()
