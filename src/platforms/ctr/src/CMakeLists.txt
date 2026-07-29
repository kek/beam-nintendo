# Copyright 2026 Karl Eklund
# Copyright 2022 Paul Guyot <pguyot@kallisys.net>
#
# Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/CMakeLists.txt).
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.13)

add_executable(atomvm_ctr main.c)
target_compile_features(atomvm_ctr PUBLIC c_std_11)
if(CMAKE_COMPILER_IS_GNUCC)
    target_compile_options(atomvm_ctr PRIVATE -Wall -Wextra)
endif()

# Core libAtomVM (cross-compiled for ARM11).
set(HAVE_PLATFORM_SMP_H OFF)
set(HAVE_PLATFORM_ATOMIC_H OFF)
add_subdirectory(${ATOMVM_ROOT}/src/libAtomVM libAtomVM)
target_link_libraries(atomvm_ctr PUBLIC libAtomVM)
target_include_directories(atomvm_ctr PUBLIC lib)

# Platform lib (sys.c, platform_nifs.c, registries).
set(PLATFORM_LIB_SUFFIX ${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR})
add_subdirectory(lib)
target_link_libraries(atomvm_ctr PRIVATE libAtomVM${PLATFORM_LIB_SUFFIX})

# libctru + citro2d (Horizon OS services: video, input, timing).
target_include_directories(atomvm_ctr PRIVATE $ENV{DEVKITPRO}/libctru/include)
target_link_directories(atomvm_ctr PRIVATE $ENV{DEVKITPRO}/libctru/lib)
target_link_libraries(atomvm_ctr PRIVATE citro2d citro3d ctru m)

# Package as a homebrew .3dsx, embedding romfs/ (app.avm lives there for M1+).
set(CTR_ROMFS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../romfs")
ctr_create_3dsx(atomvm_ctr ROMFS "${CTR_ROMFS_DIR}")
