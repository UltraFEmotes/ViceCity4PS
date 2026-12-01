# reVC for the PS4 (ps4/README.md): the OpenOrbis toolchain, a jailbroken console's homebrew. ps4/build.py configures
# with it. Compiler and linker are LLVM's own (Homebrew's llvm + lld on macOS); OpenOrbis gives the C library (musl
# headers), libc++ 11, the system libraries' stubs, SDL2 (audio + pads) and link.x.

if(NOT OO_PS4_TOOLCHAIN AND DEFINED ENV{OO_PS4_TOOLCHAIN} AND NOT "$ENV{OO_PS4_TOOLCHAIN}" STREQUAL "")
    set(OO_PS4_TOOLCHAIN "$ENV{OO_PS4_TOOLCHAIN}")
endif()
if(NOT OO_PS4_TOOLCHAIN)
    message(FATAL_ERROR "Set OO_PS4_TOOLCHAIN to the OpenOrbis PS4Toolchain folder (a release, with lib/ and bin/)")
endif()
get_filename_component(OO_PS4_TOOLCHAIN "${OO_PS4_TOOLCHAIN}" ABSOLUTE)
set(OO_PS4_TOOLCHAIN "${OO_PS4_TOOLCHAIN}" CACHE PATH "OpenOrbis PS4Toolchain" FORCE)
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES OO_PS4_TOOLCHAIN PS4_SYSROOT)

set(CMAKE_SYSTEM_NAME PS4)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(PS4 ON)

find_program(PS4_CLANG clang HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin NO_DEFAULT_PATH)
find_program(PS4_CLANGXX clang++ HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin NO_DEFAULT_PATH)
if(NOT PS4_CLANG)
    find_program(PS4_CLANG clang REQUIRED)
    find_program(PS4_CLANGXX clang++ REQUIRED)
endif()
find_program(PS4_LLD ld.lld HINTS /opt/homebrew/opt/lld/bin /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(PS4_AR llvm-ar HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin REQUIRED)
find_program(PS4_RANLIB llvm-ranlib HINTS /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin REQUIRED)

set(CMAKE_C_COMPILER "${PS4_CLANG}")
set(CMAKE_CXX_COMPILER "${PS4_CLANGXX}")
set(CMAKE_AR "${PS4_AR}" CACHE FILEPATH "" FORCE)
set(CMAKE_RANLIB "${PS4_RANLIB}" CACHE FILEPATH "" FORCE)
set(CMAKE_C_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_CXX_COMPILER_TARGET x86_64-pc-freebsd12-elf)
set(CMAKE_ASM_COMPILER "${PS4_CLANG}")
set(CMAKE_ASM_COMPILER_TARGET x86_64-pc-freebsd12-elf)

# the libraries ps4/build.py builds for the PS4 (OpenAL Soft, mpg123) land here
if(NOT PS4_SYSROOT)
    get_filename_component(PS4_SYSROOT "${CMAKE_CURRENT_LIST_DIR}/deps/sysroot" ABSOLUTE)
endif()

execute_process(COMMAND "${PS4_CLANG}" -print-resource-dir OUTPUT_VARIABLE _ps4_resource OUTPUT_STRIP_TRAILING_WHITESPACE)
# Only OpenOrbis's headers (never the host's). _GNU_SOURCE: musl's POSIX extras libc++ needs. -fPIC / -funwind-tables
# as OpenOrbis's samples. btver2: the PS4's Jaguar.
set(_ps4_flags "-D__ORBIS__ -D__PS4__ -D_GNU_SOURCE -march=btver2 -fPIC -funwind-tables -fno-omit-frame-pointer -nostdinc \
-isystem \"${_ps4_resource}/include\" -isystem \"${OO_PS4_TOOLCHAIN}/include\" -isystem \"${PS4_SYSROOT}/include\"")
# C: musl's headers typedef wchar_t again after clang's stddef.h (C++ has it built in); take clang's first and skip
# musl's (as the GTA IV port's toolchain does)
get_filename_component(_ps4_fixups "${CMAKE_CURRENT_LIST_DIR}/compat/ps4_fixups.h" ABSOLUTE)
set(CMAKE_C_FLAGS_INIT "${_ps4_flags} -D__DEFINED_wchar_t -include stddef.h -include \"${_ps4_fixups}\"")
set(CMAKE_ASM_FLAGS_INIT "${_ps4_flags}")
set(CMAKE_CXX_FLAGS_INIT "-nostdinc++ -isystem \"${OO_PS4_TOOLCHAIN}/include/c++/v1\" ${_ps4_flags} -include \"${_ps4_fixups}\"")

# Linked as OpenOrbis's samples are: crt1.o, link.x, PIE, a proper .eh_frame_hdr, no INTERP (the clang driver's
# FreeBSD default; create-fself doesn't want it).
set(CMAKE_EXE_LINKER_FLAGS_INIT "--ld-path=\"${PS4_LLD}\" -fuse-ld=lld -nostdlib -pie -Wl,--eh-frame-hdr \
-Wl,--no-dynamic-linker \"-Wl,--script=${OO_PS4_TOOLCHAIN}/link.x\" \"${OO_PS4_TOOLCHAIN}/lib/crt1.o\" \
-L\"${PS4_SYSROOT}/lib\" -L\"${OO_PS4_TOOLCHAIN}/lib\"")
set(CMAKE_CXX_STANDARD_LIBRARIES "-lc++ -lc++abi -lunwind -lc -lm -lpthread -lkernel -lSceSysmodule \
-lSceSystemService -lSceUserService -lScePad -lSceAudioOut -lSceVideoOut -lScePigletv2VSH")
set(CMAKE_C_STANDARD_LIBRARIES "${CMAKE_CXX_STANDARD_LIBRARIES}")

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(CMAKE_FIND_ROOT_PATH "${PS4_SYSROOT}" "${OO_PS4_TOOLCHAIN}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
