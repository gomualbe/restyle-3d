#include "runtime/kernel/kthread.hpp"

#include <cfenv>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#define FAB_KERN_X86_FP 1
#include <xmmintrin.h>
#endif

namespace fab::kern {

uint32_t kthread_capture_fp_env() {
#if defined(FAB_KERN_X86_FP)
    return static_cast<uint32_t>(_mm_getcsr());
#else
    std::fenv_t env{};
    if (std::fegetenv(&env) != 0) {
        return 0U;
    }
    return 0U;
#endif
}

void kthread_restore_fp_env(uint32_t mxcsr) {
#if defined(FAB_KERN_X86_FP)
    _mm_setcsr(static_cast<unsigned int>(mxcsr));
#else
    (void)mxcsr;
#endif
}

}  // namespace fab::kern
