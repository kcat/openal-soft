
#include "config.h"
#include "config_simd.h"

#include "opthelper_macros.hpp"

#ifdef HAVE_INTRIN_H
#include <intrin.h>
#endif
#if HAVE_SSE_INTRINSICS
#include <emmintrin.h>
#elif HAVE_SSE
#include <xmmintrin.h>
#endif

#if HAVE_SSE && !defined(_MM_DENORMALS_ZERO_MASK)
/* Some headers seem to be missing these? */
#define _MM_DENORMALS_ZERO_MASK 0x0040u  /* NOLINT(*-reserved-identifier) */
#define _MM_DENORMALS_ZERO_ON 0x0040u  /* NOLINT(*-reserved-identifier) */
#endif

#if HAVE_CXXMODULES
import core.fpu_ctrl;
#else
#include "core/fpu_ctrl.hpp"
#endif

#if !HAVE_SSE_INTRINSICS && HAVE_SSE
#if HAVE_CXXMODULES
import core.cpu_caps;
#else
#include "core/cpu_caps.hpp"
#endif
#endif

namespace {

#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
[[gnu::target("sse")]]
#endif
[[maybe_unused, nodiscard]]
auto disable_denormals() -> unsigned
{
#if HAVE_SSE_INTRINSICS && !defined(__powerpc64__)
    const auto state = _mm_getcsr();
    auto sseState = state;
    sseState &= ~(_MM_FLUSH_ZERO_MASK | _MM_DENORMALS_ZERO_MASK);
    sseState |= _MM_FLUSH_ZERO_ON | _MM_DENORMALS_ZERO_ON;
    _mm_setcsr(sseState);
    return state;

#elif HAVE_SSE && !defined(__powerpc64__)

    const auto state = _mm_getcsr();
    auto sseState = state;
    sseState &= ~_MM_FLUSH_ZERO_MASK;
    sseState |= _MM_FLUSH_ZERO_ON;
    if(CPUCapFlags.test(CPUCap::SSE2))
    {
        sseState &= ~_MM_DENORMALS_ZERO_MASK;
        sseState |= _MM_DENORMALS_ZERO_ON;
    }
    _mm_setcsr(sseState);
    return state;

#else

    return 0u;
#endif
}

#if defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
[[gnu::target("sse")]]
#endif
[[maybe_unused]]
auto reset_fpu(unsigned const state [[maybe_unused]]) -> void
{
#if (HAVE_SSE_INTRINSICS || HAVE_SSE) && !defined(__powerpc64__)
    _mm_setcsr(state);
#endif
}

} // namespace


auto FPUCtl::Set() noexcept NONBLOCKING -> unsigned
{
#if HAVE_SSE_INTRINSICS
    return disable_denormals();

#else

#if HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        return disable_denormals();
#endif
    return 0u;
#endif
}

auto FPUCtl::Reset(unsigned const state [[maybe_unused]]) noexcept NONBLOCKING -> void
{
#if HAVE_SSE_INTRINSICS
    reset_fpu(state);
#elif HAVE_SSE
    if(CPUCapFlags.test(CPUCap::SSE))
        reset_fpu(state);
#endif
}
