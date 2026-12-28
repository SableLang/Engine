// What dav1d's sources ask of the system and the compiler. Its own build finds
// that out by trying; here it is known, as there are three systems, two
// processors and one compiler. HAVE_ASM is given by build.sb.

#pragma once

#define CONFIG_8BPC 1
#define CONFIG_16BPC 1
#define CONFIG_LOG 0
#define CONFIG_ASM_DEBUG 0
#define TRIM_DSP_FUNCTIONS 0
#define ENDIANNESS_BIG 0

#if defined(__aarch64__) || defined(_M_ARM64)
#define ARCH_AARCH64 1
#define ARCH_X86 0
#define ARCH_X86_64 0
#else
#define ARCH_AARCH64 0
#define ARCH_X86 1
#define ARCH_X86_64 1
#endif
#define ARCH_ARM 0
#define ARCH_X86_32 0
#define ARCH_PPC64LE 0
#define ARCH_RISCV 0
#define ARCH_RV32 0
#define ARCH_RV64 0
#define ARCH_LOONGARCH 0
#define ARCH_LOONGARCH32 0
#define ARCH_LOONGARCH64 0

#ifdef __APPLE__
#define PREFIX 1
#endif

#ifdef _WIN32
#define _WIN32_WINNT 0x0601
#define UNICODE 1
#define _UNICODE 1
#define _CRT_DECLARE_NONSTDC_NAMES 1
#define HAVE_CLOCK_GETTIME 0
#define HAVE_SIGACTION 0
#define HAVE_POSIX_MEMALIGN 0
#define HAVE_UNISTD_H 0
#define HAVE_IO_H 1
#else
#define HAVE_CLOCK_GETTIME 1
#define HAVE_SIGACTION 1
#define HAVE_POSIX_MEMALIGN 1
#define HAVE_UNISTD_H 1
#define HAVE_IO_H 0
#endif

#ifdef __linux__
#define HAVE_DLSYM 1
#define HAVE_GETAUXVAL 1
#define HAVE_PTHREAD_GETAFFINITY_NP 1
#define HAVE_PTHREAD_SETAFFINITY_NP 1
#else
#define HAVE_DLSYM 0
#define HAVE_GETAUXVAL 0
#define HAVE_PTHREAD_GETAFFINITY_NP 0
#define HAVE_PTHREAD_SETAFFINITY_NP 0
#endif

#define HAVE_SYS_TYPES_H 1
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_ALLOC 0
#define HAVE_ELF_AUX_INFO 0
#define HAVE_PTHREAD_NP_H 0
#define HAVE_PTHREAD_SET_NAME_NP 0
#ifdef _WIN32
#define HAVE_PTHREAD_SETNAME_NP 0
#else
#define HAVE_PTHREAD_SETNAME_NP 1
#endif
#define HAVE_C11_GENERIC 1

// Assembler for arm64. A Clang before 17 can't be told of one extension at a
// time, so it goes without them.
#define HAVE_AS_FUNC 0
#define HAVE_AS_ARCH_DIRECTIVE 1
#define AS_ARCH_LEVEL armv8.2-a
#if defined(__clang_major__) && __clang_major__ >= 17
#define ENGINE_EXTENSIONS 1
#else
#define ENGINE_EXTENSIONS 0
#endif
#define HAVE_AS_ARCHEXT_DOTPROD_DIRECTIVE ENGINE_EXTENSIONS
#define HAVE_AS_ARCHEXT_I8MM_DIRECTIVE ENGINE_EXTENSIONS
#define HAVE_AS_ARCHEXT_SVE_DIRECTIVE ENGINE_EXTENSIONS
#define HAVE_AS_ARCHEXT_SVE2_DIRECTIVE ENGINE_EXTENSIONS
#define HAVE_DOTPROD ENGINE_EXTENSIONS
#define HAVE_I8MM ENGINE_EXTENSIONS
#define HAVE_SVE ENGINE_EXTENSIONS
#define HAVE_SVE2 ENGINE_EXTENSIONS
