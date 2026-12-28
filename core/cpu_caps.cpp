
#include "config.h"
#include "config_simd.h"

#if defined(_WIN32)
#include <windows.h>
#if !defined(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE)
#define PF_ARM_NEON_INSTRUCTIONS_AVAILABLE 19
#endif

#elif defined(HAVE_CPUID_H)

#include <cpuid.h>
#endif

/* HACK: MSVC seems to crash here with modules. */
#if HAVE_CXXMODULES && !defined(_MSC_VER)
import common.std;

import core.cpu_caps;

#else

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <ranges>
#include <string>

#include "core/cpu_caps.hpp"
#endif


auto GetCPUInfo() -> std::optional<CPUInfo>
{
    auto ret = CPUInfo{};

#if defined(_WIN32)
    if(IsProcessorFeaturePresent(PF_XMMI_INSTRUCTIONS_AVAILABLE))
        ret.mCaps.set(CPUCap::SSE);
    if(ret.mCaps.test(CPUCap::SSE) and IsProcessorFeaturePresent(PF_XMMI64_INSTRUCTIONS_AVAILABLE))
        ret.mCaps.set(CPUCap::SSE2);
    if(ret.mCaps.test(CPUCap::SSE2) and IsProcessorFeaturePresent(PF_SSE3_INSTRUCTIONS_AVAILABLE))
        ret.mCaps.set(CPUCap::SSE3);
    if(ret.mCaps.test(CPUCap::SSE3)
        and IsProcessorFeaturePresent(PF_SSE4_1_INSTRUCTIONS_AVAILABLE))
        ret.mCaps.set(CPUCap::SSE4_1);

#elif defined(HAVE_GCC_GET_CPUID) && (defined(__i386__) || defined(__x86_64__))

    static auto constexpr get_cpuid = [](unsigned const f) -> std::array<unsigned, 4>
    {
        auto regs = std::array<unsigned, 4>{};
        __get_cpuid(f, regs.data(), &regs[1], &regs[2], &regs[3]);
        return regs;
    };

    auto cpuregs = get_cpuid(0);
    if(cpuregs[0] == 0)
        return std::nullopt;

    const auto maxfunc = cpuregs[0];

    cpuregs = get_cpuid(0x80000000);
    const auto maxextfunc = cpuregs[0];

    const auto as_chars4 = std::array{
        std::bit_cast<std::array<char, 4>>(cpuregs[1]),
        std::bit_cast<std::array<char, 4>>(cpuregs[3]),
        std::bit_cast<std::array<char, 4>>(cpuregs[2])};
    auto all_chars12 = as_chars4 | std::views::join;
    ret.mVendor.append(all_chars12.begin(), all_chars12.end());

    /* Remove null chars and duplicate/unnecessary spaces. */
    using traits = std::string::traits_type;
    std::erase(ret.mVendor, '\0');
    auto iter_end = std::ranges::unique(ret.mVendor, [](const char c0, const char c1)
    { return std::isspace(traits::to_int_type(c0)) && std::isspace(traits::to_int_type(c1)); });
    ret.mVendor.erase(iter_end.begin(), iter_end.end());
    if(!ret.mVendor.empty() && std::isspace(traits::to_int_type(ret.mVendor.back())))
        ret.mVendor.pop_back();
    if(!ret.mVendor.empty() && std::isspace(traits::to_int_type(ret.mVendor.front())))
        ret.mVendor.erase(ret.mVendor.begin());

    if(maxextfunc >= 0x80000004)
    {
        const auto as_chars16 = std::array{
            std::bit_cast<std::array<char, 16>>(get_cpuid(0x80000002)),
            std::bit_cast<std::array<char, 16>>(get_cpuid(0x80000003)),
            std::bit_cast<std::array<char, 16>>(get_cpuid(0x80000004))};
        const auto all_chars48 = as_chars16 | std::views::join;
        ret.mName.append(all_chars48.begin(), all_chars48.end());

        std::erase(ret.mName, '\0');
        iter_end = std::ranges::unique(ret.mName, [](const char c0, const char c1)
        {return std::isspace(traits::to_int_type(c0)) && std::isspace(traits::to_int_type(c1));});
        ret.mName.erase(iter_end.begin(), iter_end.end());
        if(!ret.mName.empty() && std::isspace(traits::to_int_type(ret.mName.back())))
            ret.mName.pop_back();
        if(!ret.mName.empty() && std::isspace(traits::to_int_type(ret.mName.front())))
            ret.mName.erase(ret.mName.begin());
    }

    if(maxfunc >= 1)
    {
        cpuregs = get_cpuid(1);
        if((cpuregs[3]&(1<<25)))
            ret.mCaps.set(CPUCap::SSE);
        if(ret.mCaps.test(CPUCap::SSE) and (cpuregs[3]&(1<<26)))
            ret.mCaps.set(CPUCap::SSE2);
        if(ret.mCaps.test(CPUCap::SSE2) and (cpuregs[2]&(1<<0)))
            ret.mCaps.set(CPUCap::SSE3);
        if(ret.mCaps.test(CPUCap::SSE3) and (cpuregs[2]&(1<<19)))
            ret.mCaps.set(CPUCap::SSE4_1);
    }

#else

    /* Assume support for whatever's supported if we can't check for it */
#if HAVE_SSE4_1
#warning "Assuming SSE 4.1 run-time support!"
    ret.mCaps.set(CPUCap::SSE).set(CPUCap::SSE2).set(CPUCap::SSE3).set(CPUCap::SSE4_1);
#elif HAVE_SSE3
#warning "Assuming SSE 3 run-time support!"
    ret.mCaps.set(CPUCap::SSE).set(CPUCap::SSE2).set(CPUCap::SSE3);
#elif HAVE_SSE2
#warning "Assuming SSE 2 run-time support!"
    ret.mCaps.set(CPUCap::SSE).set(CPUCap::SSE2);
#elif HAVE_SSE
#warning "Assuming SSE run-time support!"
    ret.mCaps.set(CPUCap::SSE);
#endif
#endif /* CAN_GET_CPUID */

#if HAVE_NEON
#ifdef __ARM_NEON
    ret.mCaps.set(CPUCap::NEON);
#elif defined(_WIN32) && (defined(_M_ARM) || defined(_M_ARM64) || defined(_M_ARM64EC))
    if(IsProcessorFeaturePresent(PF_ARM_NEON_INSTRUCTIONS_AVAILABLE))
        ret.mCaps.set(CPUCap::NEON);
#else
#warning "Assuming NEON run-time support!"
    ret.mCaps.set(CPUCap::NEON);
#endif
#endif

    return ret;
}
