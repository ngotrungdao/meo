#ifndef VO4_NATIVE_ELF_MACHINE_H
#define VO4_NATIVE_ELF_MACHINE_H

#define VO4_ELF_X86_64 62
#define VO4_ELF_AARCH64 183

#if (defined(__linux__) || defined(__APPLE__)) && (defined(__aarch64__) || defined(__arm64__))
#define VO4_ELF_MACHINE VO4_ELF_AARCH64
#define VO4_ELF_ARM64 1
#elif defined(_WIN32) || ((defined(__linux__) || defined(__APPLE__)) && defined(__x86_64__))
#define VO4_ELF_MACHINE VO4_ELF_X86_64
#define VO4_ELF_ARM64 0
#else
#error Unsupported native ELF architecture
#endif

#endif
