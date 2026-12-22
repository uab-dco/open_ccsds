# 32-bit ARM, hard float (ARMv7), Linux, GCC cross compiler; tests run under QEMU user mode.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc-14)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++-14)
set(CMAKE_CROSSCOMPILING_EMULATOR qemu-arm)
