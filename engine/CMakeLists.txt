# Copyright © 2027 kvgpu contributors
# GPL-3.0-or-later
#
# Builds the shared engine once and both games from it:
#   amnesia-the-dark-descent
#   amnesia-a-machine-for-pigs

cmake_minimum_required(VERSION 3.16)
project(kvgpu_engine)

include(CTest)

# The bundled OALWrapper still asks for a policy version older than 3.5.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

set(EXECUTABLE_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

option(USERDIR_RESOURCES "Allow using local userdirectory resources" ON)

add_definitions(
    -Wno-switch
    -Wno-reorder
    -Wno-unused-variable
    -Wno-unused-function
)

add_subdirectory(HPL2/core core2)

if(USERDIR_RESOURCES)
    add_definitions(-DUSERDIR_RESOURCES)
endif()

set(VERSION "1.5.0")
add_subdirectory(amnesia-the-dark-descent/src/game game)
add_subdirectory(amnesia-a-machine-for-pigs/src/game game-amfp)
