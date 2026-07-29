# AtomVM ctr (Nintendo 3DS) platform.
# Configure with: -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/3DS.cmake
# Copyright 2026 Karl Eklund
# Copyright 2022 Paul Guyot <pguyot@kallisys.net>
#
# Derived from AtomVM's rp2040 port (src/platforms/rp2040/CMakeLists.txt).
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later

cmake_minimum_required(VERSION 3.13)
project(AtomVM_ctr C ASM)

# Location of the vendored upstream AtomVM (git submodule).
if(NOT DEFINED ATOMVM_ROOT)
    set(ATOMVM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party/AtomVM")
endif()
get_filename_component(ATOMVM_ROOT "${ATOMVM_ROOT}" ABSOLUTE)
list(APPEND CMAKE_MODULE_PATH "${ATOMVM_ROOT}/CMakeModules")

# Single-core VM: no pthreads/atomics/mbedtls needed on the 3DS (for now).
option(AVM_DISABLE_SMP "Disable SMP support." ON)
set(AVM_DISABLE_TASK_DRIVER ON)

add_subdirectory(src)
