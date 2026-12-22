# 32-bit PowerPC, big endian, Linux, GCC cross compiler; tests run under QEMU user mode.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR powerpc)
set(CMAKE_C_COMPILER powerpc-linux-gnu-gcc-14)
set(CMAKE_CXX_COMPILER powerpc-linux-gnu-g++-14)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-ppc)
