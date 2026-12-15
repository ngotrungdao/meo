#ifndef VO4_NATIVE_ELF_MACHINE_H
#define VO4_NATIVE_ELF_MACHINE_H

#if defined(__linux__) && defined(__aarch64__)
#define VO4_ELF_MACHINE 183
#define VO4_ELF_ARM64 1
#elif defined(_WIN32) || (defined(__linux__) && defined(__x86_64__))
#define VO4_ELF_MACHINE 62
#define VO4_ELF_ARM64 0
#else
#error Unsupported native ELF architecture
#endif

#endif
