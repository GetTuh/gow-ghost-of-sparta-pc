# CMake toolchain for the PortMaster build: Linux on 64-bit ARM, cross-compiled
# from an x86-64 build container (packaging/portmaster/Containerfile).
#
# The target system is the Debian 11 arm64 sysroot in /opt/sysroot (glibc
# 2.31, so the program runs on the firmwares PortMaster supports), with libc++
# built against it and linked in statically, and SDL3, FFmpeg and the Vulkan
# headers installed in its /usr/local.
#
# Tuned for the Cortex-A53 of the TrimUI Smart Pro (Allwinner A133P): an
# in-order core, where the compiler's instruction scheduling matters. The
# result still runs on any ARMv8-A CPU.

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_SYSROOT /opt/sysroot)
set(CMAKE_C_COMPILER /opt/cross/bin/aarch64-linux-gnu-clang)
set(CMAKE_CXX_COMPILER /opt/cross/bin/aarch64-linux-gnu-clang++)
set(CMAKE_AR /usr/bin/llvm-ar-19 CACHE FILEPATH "")
set(CMAKE_RANLIB /usr/bin/llvm-ranlib-19 CACHE FILEPATH "")
set(CMAKE_NM /usr/bin/llvm-nm-19 CACHE FILEPATH "")
set(CMAKE_STRIP /usr/bin/llvm-strip-19 CACHE FILEPATH "")
set(CMAKE_OBJCOPY /usr/bin/llvm-objcopy-19 CACHE FILEPATH "")
set(CMAKE_OBJDUMP /usr/bin/llvm-objdump-19 CACHE FILEPATH "")

set(PORTMASTER_CPU_FLAGS "-mcpu=cortex-a53 -mfix-cortex-a53-835769")
set(CMAKE_C_FLAGS_INIT "${PORTMASTER_CPU_FLAGS}")
set(CMAKE_CXX_FLAGS_INIT "${PORTMASTER_CPU_FLAGS}")
# libc++ (and the libc++abi inside it) is linked in statically; its symbols
# stay private, so they cannot clash with a graphics driver's libstdc++.
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "-static-libstdc++ -Wl,--exclude-libs,libc++.a -Wl,--fix-cortex-a53-843419")
set(CMAKE_SHARED_LINKER_FLAGS_INIT
    "-static-libstdc++ -Wl,--exclude-libs,libc++.a -Wl,--fix-cortex-a53-843419")
set(CMAKE_MODULE_LINKER_FLAGS_INIT
    "-static-libstdc++ -Wl,--exclude-libs,libc++.a -Wl,--fix-cortex-a53-843419")

# Libraries and headers from the target system only; programs that run during
# the build (Python, glslangValidator, ccache) from the build container.
set(CMAKE_FIND_ROOT_PATH /opt/sysroot)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_PREFIX_PATH /usr/local)
