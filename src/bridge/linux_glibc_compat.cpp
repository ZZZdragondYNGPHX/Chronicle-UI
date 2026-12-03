// Keep host compiler-generated calls within the official DFHack Linux ABI.
// These adapters use public, baseline-versioned libc/libstdc++ entry points.
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <exception>
#include <ios>
#include <vector>

extern "C" {
#define BASE(name, result, args) \
    result baseline_##name args; \
    asm(".symver baseline_" #name "," #name "@GLIBC_2.2.5")
BASE(acosf, float, (float));
BASE(atan2f, float, (float, float));
BASE(sqrtf, float, (float));
BASE(fmodf, float, (float, float));
BASE(hypotf, float, (float, float));
BASE(vsscanf, int, (const char*, const char*, va_list));
BASE(strtol, long, (const char*, char**, int));
BASE(dlopen, void*, (const char*, int));
BASE(dlsym, void*, (void*, const char*));
BASE(dlclose, int, (void*));
#undef BASE
float __wrap_acosf(float x) { return baseline_acosf(x); }
float __wrap_atan2f(float y, float x) { return baseline_atan2f(y, x); }
float __wrap_sqrtf(float x) { return baseline_sqrtf(x); }
float __wrap_fmodf(float x, float y) { return baseline_fmodf(x, y); }
float __wrap_hypotf(float x, float y) { return baseline_hypotf(x, y); }
void* __wrap_dlopen(const char* name, int flags) { return baseline_dlopen(name, flags); }
void* __wrap_dlsym(void* handle, const char* name) { return baseline_dlsym(handle, name); }
int __wrap_dlclose(void* handle) { return baseline_dlclose(handle); }
long __wrap___isoc23_strtol(const char* nptr, char** endptr, int base) {
    return baseline_strtol(nptr, endptr, base);
}
int __wrap___isoc23_sscanf(const char* input, const char* format, ...) {
    va_list args;
    va_start(args, format);
    const int result = baseline_vsscanf(input, format, args);
    va_end(args);
    return result;
}
void __wrap__ZSt21ios_base_library_initv() {
    static std::ios_base::Init streams;
}
// GCC's cold string replacement entry point is an in-place overlapping copy.
// Preserve the source before shifting the tail; the caller updates size/NUL.
void __wrap__ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE15_M_replace_coldEPcmPKcmm(
        void*, char* destination, std::size_t removed, const char* source,
        std::size_t inserted, std::size_t tail) {
    const std::vector<char> preserved(source, source + inserted);
    if (tail && removed != inserted)
        std::memmove(destination + inserted, destination + removed, tail);
    if (inserted) std::memcpy(destination, preserved.data(), inserted);
}
void* __cxa_begin_catch(void*) noexcept;
[[noreturn]] void __wrap___cxa_call_terminate(void* exception) noexcept {
    __cxa_begin_catch(exception);
    std::terminate();
}
}
