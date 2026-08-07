# Copyright 2026 Karl Eklund
# Copyright 2022 Paul Guyot <pguyot@kallisys.net>
#
# Derived from AtomVM's rp2040 port (src/platforms/rp2040/src/lib/CMakeLists.txt).
#
# SPDX-License-Identifier: Apache-2.0 OR LGPL-2.1-or-later
cmake_minimum_required(VERSION 3.13)

set(HEADER_FILES
    ctr_convert.h
    ctr_sys.h
    platform_nifs.h
    platform_defaultatoms.h
)

set(SOURCE_FILES
    sys.c
    ctr_convert.c
    platform_nifs.c
    platform_defaultatoms.c
)

add_library(libAtomVM${PLATFORM_LIB_SUFFIX} STATIC ${SOURCE_FILES} ${HEADER_FILES})
target_compile_features(libAtomVM${PLATFORM_LIB_SUFFIX} PUBLIC c_std_11)
if(CMAKE_COMPILER_IS_GNUCC)
    target_compile_options(libAtomVM${PLATFORM_LIB_SUFFIX} PRIVATE -Wall -Wextra)
endif()

# Core headers (sys.h, globalcontext.h, ...) and libctru headers (3ds.h).
target_link_libraries(libAtomVM${PLATFORM_LIB_SUFFIX} PUBLIC libAtomVM)
target_include_directories(libAtomVM${PLATFORM_LIB_SUFFIX} PRIVATE $ENV{DEVKITPRO}/libctru/include)
