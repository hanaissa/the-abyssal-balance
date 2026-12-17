# FreeRTOS-Kernel (vendored)

Trimmed copy of https://github.com/FreeRTOS/FreeRTOS-Kernel tag **V11.1.0**
(commit f388a5c8078e152913e4eb3c5d75bf89561392df), MIT licence (LICENSE.md).

Only what the RP2040 build needs is kept: the kernel sources, `include/`,
`portable/ThirdParty/GCC/RP2040/` (Raspberry Pi port and CMake import) and
`portable/MemMang/heap_4.c`. Files are unmodified.
