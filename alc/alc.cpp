/**
 * OpenAL cross platform audio library
 * Copyright (C) 1999-2007 by authors.
 * This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 *  License along with this library; if not, write to the
 *  Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 * Or go to http://www.gnu.org/copyleft/lgpl.html
 */

#include "config.h"
#include "config_backends.h"
#include "config_simd.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include "alc/effects/base.h"
#include "core/voice_change.h"
#include "funcalias_macros.hpp"
#include "inprogext.h"

#if ALSOFT_EAX
#include "al/eax/api.h"
#endif

#if HAVE_CXXMODULES
/* HACK: GCC 16 seems to have an issue when trying to use the StereoEncoding
 * enum in an optional when it's defined through the module. Including the
 * header to directly define it seems to work around it.
 */
#if !defined(__INTEL_COMPILER) && !defined(__clang__) && defined(__GNUC__) && __GNUC__ == 16
#include "alc/device.h"
#endif
import common.std;
import openal;

import al.iface;
import alc.alconfig;
import alc.alu;
import alc.context;
import alc.device;
import alc.export_list;
import alc.version_strings;
import alstring;
import atomic;
import backends.base;
import backends.exception;
import core.ambi_utils;
import core.bformatdec;
import core.bs2b;
import core.cpu_caps;
import core.devformat;
import core.effectslot;
import core.except;
import core.filters.nfc;
import core.fpu_ctrl;
import core.front_stablizer;
import core.helpers;
import core.hrtf;
import core.logging;
import core.mastering;
import core.mixer.hrtfdefs;
import core.mixparams;
import core.tsmefilter;
import core.uhjfilter;
import core.voice;
import envutils;
import flexarray;
import fmtlib;
import format;
import gsl;
import intrusive_ptr;
import numeric;
import opthelpers;
import zstring_view;
import zudl;
#include "gsl_macros.hpp"

#if ALSOFT_EAX
import eax.effect;
#endif

#else

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <numbers>
#include <optional>
#include <ranges>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"
#include "AL/efx.h"

#include "al/auxeffectslot.h"
#include "al/buffer.h"
#include "al/debug.h"
#include "al/effect.h"
#include "al/filter.h"
#include "al/source.h"
#include "alc/alconfig.hpp"
#include "alc/alu.hpp"
#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alc/context.hpp"
#include "alc/device.h"
#include "alc/export_list.hpp"
#include "alc/version_strings.hpp"
#include "alformat.hpp"
#include "alformatzsv.hpp"
#include "alstring.h"
#include "atomic.hpp"
#include "core/ambidefs.h"
#include "core/bformatdec.hpp"
#include "core/bs2b.hpp"
#include "core/cpu_caps.hpp"
#include "core/devformat.hpp"
#include "core/effectslot.h"
#include "core/except.hpp"
#include "core/filters/nfc.hpp"
#include "core/fpu_ctrl.hpp"
#include "core/front_stablizer.hpp"
#include "core/helpers.hpp"
#include "core/hrtf.hpp"
#include "core/logging.h"
#include "core/mastering.hpp"
#include "core/mixer/hrtfdefs.hpp"
#include "core/mixparams.hpp"
#include "core/tsmefilter.hpp"
#include "core/uhjfilter.hpp"
#include "core/voice.h"
#include "envutils.hpp"
#include "flexarray.hpp"
#include "fmt/format.h"
#include "fmt/ranges.h"
#include "gsl/gsl"
#include "intrusive_ptr.hpp"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#if ALSOFT_EAX
#include "al/eax/effect.hpp"
#endif
#endif


/************************************************
 * Library initialization
 ************************************************/
#if defined(_WIN32) && !defined(AL_LIBTYPE_STATIC)
/* NOLINTNEXTLINE(misc-use-internal-linkage) Needs external linkage for Windows. */
auto APIENTRY DllMain(HINSTANCE module, DWORD reason, LPVOID /*reserved*/) -> BOOL
{
    switch(reason)
    {
    case DLL_PROCESS_ATTACH:
        /* Pin the DLL so we won't get unloaded until the process terminates */
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<WCHAR*>(module), &module); /* NOLINT(cppcoreguidelines-pro-type-reinterpret-cast) */
        break;
    }
    return TRUE;
}
#endif

namespace {

using namespace std::string_view_literals;
using namespace al::zstring_view_literals;
using std::chrono::seconds;
using std::chrono::nanoseconds;

using voidp = void*;

#if __has_cpp_attribute(gnu::used)
#define DECL_USED [[gnu::used]]
#else
#define DECL_USED
#endif
DECL_USED [[maybe_unused]] auto gProcessRunning = true;
struct ProcessWatcher {
    /* Force a non-trivial constructor so the destructor is set to run at the
     * appropriate time.
     * NOLINTNEXTLINE(modernize-use-equals-default) */
    ProcessWatcher() noexcept { gProcessRunning = true; }
    ~ProcessWatcher() { gProcessRunning = false; }
    ProcessWatcher(const ProcessWatcher&) = delete;
    auto operator=(const ProcessWatcher&) -> ProcessWatcher& = delete;
};
DECL_USED [[maybe_unused]] auto gProcessWatcher = ProcessWatcher{};

/************************************************
 * Backends
 ************************************************/
struct BackendInfo {
    std::string_view name;
    BackendFactory& (*getFactory)();
};

constinit auto BackendList = std::to_array<BackendInfo>({
#if HAVE_PIPEWIRE
    {"pipewire"sv, PipeWireBackendFactory::getFactory},
#endif
#if HAVE_PULSEAUDIO
    {"pulse"sv, PulseBackendFactory::getFactory},
#endif
#if HAVE_WASAPI
    {"wasapi"sv, WasapiBackendFactory::getFactory},
#endif
#if HAVE_COREAUDIO
    {"core"sv, CoreAudioBackendFactory::getFactory},
#endif
#if HAVE_OBOE
    {"oboe"sv, OboeBackendFactory::getFactory},
#endif
#if HAVE_OPENSL
    {"opensl"sv, OSLBackendFactory::getFactory},
#endif
#if HAVE_ALSA
    {"alsa"sv, AlsaBackendFactory::getFactory},
#endif
#if HAVE_SOLARIS
    {"solaris"sv, SolarisBackendFactory::getFactory},
#endif
#if HAVE_SNDIO
    {"sndio"sv, SndIOBackendFactory::getFactory},
#endif
#if HAVE_OSS
    {"oss"sv, OSSBackendFactory::getFactory},
#endif
#if HAVE_DSOUND
    {"dsound"sv, DSoundBackendFactory::getFactory},
#endif
#if HAVE_WINMM
    {"winmm"sv, WinMMBackendFactory::getFactory},
#endif
#if HAVE_PORTAUDIO
    {"port"sv, PortBackendFactory::getFactory},
#endif
#if HAVE_SDL3
    {"sdl3"sv, SDL3BackendFactory::getFactory},
#endif
#if HAVE_SDL2
    {"sdl2"sv, SDL2BackendFactory::getFactory},
#endif
#if HAVE_JACK
    {"jack"sv, JackBackendFactory::getFactory},
#endif

    {"null"sv, NullBackendFactory::getFactory},
#if HAVE_WAVE
    {"wave"sv, WaveBackendFactory::getFactory},
#endif
});


/* The default name string is the enumerated basic device names (currently only
 * one), with two null chars at the end (one explicit, the second implied by
 * the string literal). The returned string view doesn't count either in its
 * length.
 */
[[nodiscard]] constexpr
auto GetDefaultName() noexcept { return al::zstring_view{"OpenAL Soft\0"}; }
[[nodiscard]] constexpr auto GetNoErrorString() noexcept { return "No Error"_zsv; }
[[nodiscard]] constexpr auto GetInvalidDeviceString() noexcept { return "Invalid Device"_zsv; }
[[nodiscard]] constexpr auto GetInvalidContextString() noexcept { return "Invalid Context"_zsv; }
[[nodiscard]] constexpr auto GetInvalidEnumString() noexcept { return "Invalid Enum"_zsv; }
[[nodiscard]] constexpr auto GetInvalidValueString() noexcept { return "Invalid Value"_zsv; }
[[nodiscard]] constexpr auto GetOutOfMemoryString() noexcept { return "Out of Memory"_zsv; }

#ifdef _WIN32
[[nodiscard]] constexpr auto GetDevicePrefix() noexcept { return "OpenAL Soft on "sv; }
#else
[[nodiscard]] constexpr auto GetDevicePrefix() noexcept { return std::string_view{}; }
#endif

/************************************************
 * Global variables
 ************************************************/

/* Enumerated device names */
auto alcAllDevicesArray = std::vector<std::string>{};
auto alcCaptureDeviceArray = std::vector<std::string>{};
auto alcAllDevicesList = std::string{};
auto alcCaptureDeviceList = std::string{};

/* Default is always the first in the list */
auto alcDefaultAllDevicesSpecifier = std::string{};
auto alcCaptureDefaultDeviceSpecifier = std::string{};

/* Flag to specify if alcSuspendContext/alcProcessContext should defer/process
 * updates.
 */
auto SuspendDefers = true;

/* Initial seed for dithering. */
constexpr auto DitherRNGSeed = 22222u;


/************************************************
 * ALC information
 ************************************************/
[[nodiscard]] constexpr auto GetNoDeviceExtString() noexcept -> al::zstring_view
{
    return "ALC_ENUMERATE_ALL_EXT "
        "ALC_ENUMERATION_EXT "
        "ALC_EXT_CAPTURE "
        "ALC_EXT_direct_context "
        "ALC_EXT_EFX "
        "ALC_EXT_thread_local_context "
        "ALC_SOFT_loopback "
        "ALC_SOFT_loopback_bformat "
        "ALC_SOFT_reopen_device "
        "ALC_SOFT_system_events"_zsv;
}
[[nodiscard]] constexpr auto GetExtensionString() noexcept -> al::zstring_view
{
    return "ALC_ENUMERATE_ALL_EXT "
        "ALC_ENUMERATION_EXT "
        "ALC_EXT_CAPTURE "
        "ALC_EXT_debug "
        "ALC_EXT_DEDICATED "
        "ALC_EXT_direct_context "
        "ALC_EXT_disconnect "
        "ALC_EXT_EFX "
        "ALC_EXT_thread_local_context "
        "ALC_SOFT_device_clock "
        "ALC_SOFT_HRTF "
        "ALC_SOFT_loopback "
        "ALC_SOFT_loopback_bformat "
        "ALC_SOFT_output_limiter "
        "ALC_SOFT_output_mode "
        "ALC_SOFT_pause_device "
        "ALC_SOFT_reopen_device "
        "ALC_SOFT_system_events "
        "ALC_SOFTX_auxiliary_slot_request"_zsv;
}

/* Returns the above NoDeviceExt string as an array of string_views. */
[[nodiscard]] consteval auto GetNoDeviceExtArray() noexcept
{
    constexpr auto extlist = GetNoDeviceExtString();
    auto ret = std::array<std::string_view, std::ranges::count(extlist, ' ')+1>{};
    std::ranges::transform(extlist | std::views::split(' '), ret.begin(),
        [](std::ranges::contiguous_range auto&& namerange) -> std::string_view
    { return std::string_view{std::to_address(namerange.begin()), namerange.size()}; });
    return ret;
}
/* Returns the above Extension string as an array of string_views. */
[[nodiscard]] consteval auto GetExtensionArray() noexcept
{
    constexpr auto extlist = GetExtensionString();
    auto ret = std::array<std::string_view, std::ranges::count(extlist, ' ')+1>{};
    std::ranges::transform(extlist | std::views::split(' '), ret.begin(),
        [](std::ranges::contiguous_range auto&& namerange) -> std::string_view
    { return std::string_view{std::to_address(namerange.begin()), namerange.size()}; });
    return ret;
}


constexpr auto alcMajorVersion = 1;
constexpr auto alcMinorVersion = 1;

constexpr auto alcEFXMajorVersion = 1;
constexpr auto alcEFXMinorVersion = 0;


using DeviceRef = al::intrusive_ptr<al::Device>;


template<typename ...Ts>
struct overloaded : Ts... { using Ts::operator()...; };

template<typename ...Ts>
overloaded(Ts...) -> overloaded<Ts...>;

/************************************************
 * Device lists
 ************************************************/
auto DeviceList = std::vector<gsl::not_null<al::Device*>>{};
auto ContextList = std::vector<gsl::not_null<al::Context*>>{};

auto ListLock = std::recursive_mutex{}; /* NOLINT(cert-err58-cpp) May throw on construction? */


void alc_initconfig()
{
    if(const auto loglevel = al::getenv("ALSOFT_LOGLEVEL"))
    {
        try {
            auto endpos = std::size_t{};
            auto const lvl = std::stoi(*loglevel, &endpos);
            if(endpos < loglevel->size())
                ERR("Excess characters in ALSOFT_LOGLEVEL: \"{}\"",
                    std::string_view{*loglevel}.substr(endpos));
            else if(lvl >= al::to_underlying(LogLevel::Trace))
                gLogLevel = LogLevel::Trace;
            else if(lvl <= al::to_underlying(LogLevel::Disable))
                gLogLevel = LogLevel::Disable;
            else
                gLogLevel = gsl::narrow_cast<LogLevel>(lvl);
        }
        catch(std::exception& e) {
            ERR("Caught exception parsing ALSOFT_LOGLEVEL: {}", e.what());
        }
    }

#ifdef _WIN32
    if(const auto logfile = al::getenv(L"ALSOFT_LOGFILE"))
        al_open_logfile(*logfile);
#else
    if(const auto logfile = al::getenv("ALSOFT_LOGFILE"))
        al_open_logfile(al::char_as_u8(*logfile));
#endif

    TRACE("Initializing library v{}-{} {}", GetBuildVersionString(), GetBuildCommitHashString(),
        GetBuildBranchString());
    TRACE("{}", fmt::format("Supported backends: {}",
        fmt::join(BackendList | std::views::transform(&BackendInfo::name), ", ")));

    ReadALConfig();

    if(auto const suspendmode = al::getenv("__ALSOFT_SUSPEND_CONTEXT"))
    {
        if(al::ci_equal(*suspendmode, "ignore"sv))
        {
            SuspendDefers = false;
            TRACE("Selected context suspend behavior, \"ignore\"");
        }
        else
            ERR("Unhandled context suspend behavior setting: \"{}\"", *suspendmode);
    }

    auto capfilter = CPUCapBitset{};
#if HAVE_NEON
    capfilter.set(CPUCap::NEON);
#endif
#if HAVE_SSE4_1
    capfilter.set(CPUCap::SSE).set(CPUCap::SSE2).set(CPUCap::SSE3).set(CPUCap::SSE4_1);
#elif HAVE_SSE3
    capfilter.set(CPUCap::SSE).set(CPUCap::SSE2).set(CPUCap::SSE3);
#elif HAVE_SSE2
    capfilter.set(CPUCap::SSE).set(CPUCap::SSE2);
#elif HAVE_SSE
    capfilter.set(CPUCap::SSE);
#endif
    if(auto cpuopt = ConfigValueStr({}, {}, "disable-cpu-exts"sv))
    {
        if(auto const cpulist = std::string_view{*cpuopt}; al::ci_equal(cpulist, "all"sv))
            capfilter.reset();
        else
        {
            std::ranges::for_each(cpulist | std::views::split(','),
                [&capfilter](std::ranges::contiguous_range auto&& namerange)
            {
                auto entry = std::string_view{std::to_address(namerange.begin()),
                    namerange.size()};
                constexpr auto wspace_chars = " \t\n\f\r\v"sv;
                entry.remove_prefix(std::min(entry.find_first_not_of(wspace_chars), entry.size()));
                entry.remove_suffix(entry.size() - (entry.find_last_not_of(wspace_chars)+1));
                if(entry.empty())
                    return;

                if(al::ci_equal(entry, "sse"sv))
                    capfilter.reset(CPUCap::SSE);
                else if(al::ci_equal(entry, "sse2"sv))
                    capfilter.reset(CPUCap::SSE2);
                else if(al::ci_equal(entry, "sse3"sv))
                    capfilter.reset(CPUCap::SSE3);
                else if(al::ci_equal(entry, "sse4.1"sv))
                    capfilter.reset(CPUCap::SSE4_1);
                else if(al::ci_equal(entry, "neon"sv))
                    capfilter.reset(CPUCap::NEON);
                else
                    WARN("Invalid CPU extension \"{}\"", entry);
            });
        }
    }
    if(auto const cpuopt = GetCPUInfo())
    {
        if(!cpuopt->mVendor.empty() || !cpuopt->mName.empty())
        {
            TRACE("Vendor ID: \"{}\"", cpuopt->mVendor);
            TRACE("Name: \"{}\"", cpuopt->mName);
        }
        auto const caps = cpuopt->mCaps;
        auto do_test = [capfilter, caps](CPUCap const cap, std::string_view const on,
            std::string_view const off) -> std::string_view
        {
            return capfilter.test(cap) ? caps.test(cap) ? on : off : ""sv;
        };
        TRACE("Extensions:{}{}{}{}{}{}",
            do_test(CPUCap::SSE,    " +SSE"sv,    " -SSE"sv),
            do_test(CPUCap::SSE2,   " +SSE2"sv,   " -SSE2"sv),
            do_test(CPUCap::SSE3,   " +SSE3"sv,   " -SSE3"sv),
            do_test(CPUCap::SSE4_1, " +SSE4_1"sv, " -SSE4_1"sv),
            do_test(CPUCap::NEON,   " +NEON"sv,   " -NEON"sv),
            capfilter.none() ? " -none-"sv : ""sv);
        CPUCapFlags = caps & capfilter;
    }

    if(auto priopt = ConfigValueI32({}, {}, "rt-prio"sv))
        RTPrioLevel = *priopt;
    if(auto limopt = ConfigValueBool({}, {}, "rt-time-limit"sv))
        AllowRTTimeLimit = *limopt;

    {
        auto compatflags = CompatFlagBitset{};
        static constexpr auto checkflag = [](al::zstring_view const envname,
            std::string_view const optname) -> bool
        {
            try {
                if(auto const optval = al::getenv(envname))
                    return al::ci_equal(*optval, "true"sv) or std::stoi(*optval) == 1;
            }
            catch(std::exception& e) {
                ERR("Exception checking {} flag: {}", optname, e.what());
            }
            return ConfigValueBool({}, "game_compat", optname).value_or(false);
        };
        sBufferSubDataCompat = checkflag("__ALSOFT_ENABLE_SUB_DATA_EXT"_zsv,
            "enable-sub-data-ext"sv);
        compatflags.set(CompatFlags::ReverseX, checkflag("__ALSOFT_REVERSE_X"_zsv, "reverse-x"sv));
        compatflags.set(CompatFlags::ReverseY, checkflag("__ALSOFT_REVERSE_Y"_zsv, "reverse-y"sv));
        compatflags.set(CompatFlags::ReverseZ, checkflag("__ALSOFT_REVERSE_Z"_zsv, "reverse-z"sv));

        aluInit(compatflags, ConfigValueF32({}, "game_compat"sv, "nfc-scale"sv).value_or(1.0f));
    }
    Voice::InitMixer(ConfigValueStr({}, {}, "resampler"sv));

    if(auto uhjfiltopt = ConfigValueStr({}, "uhj"sv, "decode-filter"sv))
    {
        if(al::ci_equal(*uhjfiltopt, "fir256"sv))
            UhjDecodeQuality = UhjQualityType::FIR256;
        else if(al::ci_equal(*uhjfiltopt, "fir512"sv))
            UhjDecodeQuality = UhjQualityType::FIR512;
        else if(al::ci_equal(*uhjfiltopt, "iir"sv))
            UhjDecodeQuality = UhjQualityType::IIR;
        else
            WARN("Unsupported uhj/decode-filter: {}", *uhjfiltopt);
    }
    if(auto uhjfiltopt = ConfigValueStr({}, "uhj"sv, "encode-filter"sv))
    {
        if(al::ci_equal(*uhjfiltopt, "fir256"sv))
            UhjEncodeQuality = UhjQualityType::FIR256;
        else if(al::ci_equal(*uhjfiltopt, "fir512"sv))
            UhjEncodeQuality = UhjQualityType::FIR512;
        else if(al::ci_equal(*uhjfiltopt, "iir"sv))
            UhjEncodeQuality = UhjQualityType::IIR;
        else
            WARN("Unsupported uhj/encode-filter: {}", *uhjfiltopt);
    }

    if(auto tsmefiltopt = ConfigValueStr({}, "tsme"sv, "decode-filter"sv))
    {
        if(al::ci_equal(*tsmefiltopt, "fir256"sv))
            TsmeDecodeQuality = TsmeQualityType::FIR256;
        else if(al::ci_equal(*tsmefiltopt, "fir512"sv))
            TsmeDecodeQuality = TsmeQualityType::FIR512;
        else if(al::ci_equal(*tsmefiltopt, "iir"sv))
            TsmeDecodeQuality = TsmeQualityType::IIR;
        else
            WARN("Unsupported tsme/decode-filter: {}", *tsmefiltopt);
    }
    if(auto tsmefiltopt = ConfigValueStr({}, "tsme"sv, "encode-filter"sv))
    {
        if(al::ci_equal(*tsmefiltopt, "fir256"sv))
            TsmeEncodeQuality = TsmeQualityType::FIR256;
        else if(al::ci_equal(*tsmefiltopt, "fir512"sv))
            TsmeEncodeQuality = TsmeQualityType::FIR512;
        else if(al::ci_equal(*tsmefiltopt, "iir"sv))
            TsmeEncodeQuality = TsmeQualityType::IIR;
        else
            WARN("Unsupported tsme/encode-filter: {}", *tsmefiltopt);
    }

    if(auto traperr = al::getenv("ALSOFT_TRAP_ERROR"); traperr
        and (al::ci_equal(*traperr, "true"sv) or std::strtol(traperr->c_str(), nullptr, 0) == 1))
    {
        TrapALError  = true;
        al::Device::sTrapALCError = true;
    }
    else
    {
        traperr = al::getenv("ALSOFT_TRAP_AL_ERROR");
        if(traperr)
            TrapALError = al::ci_equal(*traperr, "true"sv)
                or std::strtol(traperr->c_str(), nullptr, 0) == 1;
        else
            TrapALError = ConfigValueBool({}, {}, "trap-al-error"sv).value_or(false);

        traperr = al::getenv("ALSOFT_TRAP_ALC_ERROR");
        if(traperr)
            al::Device::sTrapALCError = al::ci_equal(*traperr, "true"sv)
                or std::strtol(traperr->c_str(), nullptr, 0) == 1;
        else
            al::Device::sTrapALCError = ConfigValueBool({}, {}, "trap-alc-error"sv)
                .value_or(false);
    }

    if(auto boostopt = ConfigValueF32({}, "reverb"sv, "boost"sv))
    {
        const auto valf = std::isfinite(*boostopt) ? std::clamp(*boostopt, -24.0f, 24.0f) : 0.0f;
        ReverbBoost *= std::pow(10.0f, valf / 20.0f);
    }

    auto backends = std::span{BackendList}.subspan(0);
    auto drvopt = al::getenv("ALSOFT_DRIVERS");
    if(!drvopt) drvopt = ConfigValueStr({}, {}, "drivers"sv);
    if(drvopt)
    {
        auto BackendListEnd = backends.end();
        auto backendlist_cur = backends.begin();
        auto endlist = true;

        std::ranges::for_each(*drvopt | std::views::split(','),
            [backends,&BackendListEnd,&backendlist_cur,&endlist]
            (std::ranges::contiguous_range auto&& namerange)
        {
            auto entry = std::string_view{std::to_address(namerange.begin()), namerange.size()};

            constexpr auto whitespace_chars = " \t\n\f\r\v"sv;
            entry.remove_prefix(std::min(entry.find_first_not_of(whitespace_chars), entry.size()));
            entry.remove_suffix(entry.size() - (entry.find_last_not_of(whitespace_chars)+1));
            if(entry.empty())
            {
                endlist = false;
                return;
            }
            endlist = true;

            const auto delitem = (!entry.empty() && entry.front() == '-');
            if(delitem) entry.remove_prefix(1);

#ifdef HAVE_WASAPI
            /* HACK: For backwards compatibility, convert backend references of
             * mmdevapi to wasapi. This should eventually be removed.
             */
            if(entry == "mmdevapi"sv)
                entry = "wasapi"sv;
#endif

            const auto this_backend = std::ranges::find(backends.begin(), BackendListEnd, entry,
                &BackendInfo::name);
            if(this_backend == BackendListEnd)
                return;

            if(delitem)
                BackendListEnd = std::move(this_backend+1, BackendListEnd, this_backend);
            else
                backendlist_cur = std::rotate(backendlist_cur, this_backend, this_backend+1);
        });

        if(endlist)
            BackendListEnd = backendlist_cur;
        backends = std::span{backends.begin(), BackendListEnd};
    }
    else
    {
        /* Exclude the null and wave writer backends from being considered by
         * default. This ensures there will be no available devices if none of
         * the normal backends are usable, rather than pretending there is a
         * device but outputs nowhere.
         */
        auto const iter = std::ranges::find(backends, "null"sv, &BackendInfo::name);
        backends = std::span{backends.begin(), iter};
    }

    std::ignore = std::ranges::find_if(backends, [](const BackendInfo &backend)
    {
        auto &factory = backend.getFactory();
        if(!factory.init())
        {
            WARN("Failed to initialize backend \"{}\"", backend.name);
            return false;
        }

        TRACE("Initialized backend \"{}\"", backend.name);
        if(!PlaybackFactory && factory.querySupport(BackendType::Playback))
        {
            PlaybackFactory = &factory;
            TRACE("Added \"{}\" for playback", backend.name);
        }
        if(!CaptureFactory && factory.querySupport(BackendType::Capture))
        {
            CaptureFactory = &factory;
            TRACE("Added \"{}\" for capture", backend.name);
        }

        return (PlaybackFactory && CaptureFactory);
    });

    LoopbackBackendFactory::getFactory().init();

    if(!PlaybackFactory)
        WARN("No playback backend available!");
    if(!CaptureFactory)
        WARN("No capture backend available!");

    if(auto exclopt = ConfigValueStr({}, {}, "excludefx"sv))
    {
        std::ranges::for_each(*exclopt | std::views::split(','),
            [](std::ranges::contiguous_range auto&& namerange) noexcept
        {
            const auto entry = std::string_view{std::to_address(namerange.begin()),
                namerange.size()};
            std::ranges::for_each(gEffectList, [entry](const EffectList &effectitem) noexcept
            {
                if(entry == effectitem.name)
                    DisabledEffects.set(effectitem.type);
            });
        });
    }

    InitEffect(al::Context::sDefaultEffect);
    auto defrevopt = al::getenv("ALSOFT_DEFAULT_REVERB");
    if(!defrevopt) defrevopt = ConfigValueStr({}, {}, "default-reverb"sv);
    if(defrevopt) LoadReverbPreset(*defrevopt, al::Context::sDefaultEffect);

#if ALSOFT_EAX
    if(const auto eax_enable_opt = ConfigValueBool({}, "eax", "enable"))
    {
        eax_g_is_enabled = *eax_enable_opt;
        if(!eax_g_is_enabled)
            TRACE("EAX disabled by a configuration.");
    }
    else
        eax_g_is_enabled = true;

    if((DisabledEffects.test(EffectTypeFlag::EaxReverb)
            || DisabledEffects.test(EffectTypeFlag::Chorus)) && eax_g_is_enabled)
    {
        eax_g_is_enabled = false;
        TRACE("EAX disabled because {} disabled.",
            (DisabledEffects.test(EffectTypeFlag::EaxReverb)
                && DisabledEffects.test(EffectTypeFlag::Chorus))
                ? "EAXReverb and Chorus are"sv :
            DisabledEffects.test(EffectTypeFlag::EaxReverb) ? "EAXReverb is"sv :
            DisabledEffects.test(EffectTypeFlag::Chorus) ? "Chorus is"sv : ""sv);
    }

    if(eax_g_is_enabled)
    {
        if(auto optval = al::getenv("ALSOFT_EAX_TRACE_COMMITS"))
        {
            EaxTraceCommits = al::ci_equal(*optval, "true"sv)
                or std::strtol(optval->c_str(), nullptr, 0) == 1;
        }
        else
            EaxTraceCommits = ConfigValueBool({}, "eax"sv, "trace-commits"sv).value_or(false);
    }
#endif // ALSOFT_EAX

    /* Place a static process watcher after initialization, so gProcessRunning
     * is cleared early during teardown.
     */
    DECL_USED [[maybe_unused]] static const
    auto sProcessWatcher = ProcessWatcher{};
}
void InitConfig()
{
    static constinit auto init_once = std::once_flag{};
    std::call_once(init_once, [] { alc_initconfig(); });
}


/************************************************
 * Device enumeration
 ************************************************/
void ProbeAllDevicesList()
{
    InitConfig();

    auto listlock = std::lock_guard{ListLock};
    if(!PlaybackFactory)
    {
        decltype(alcAllDevicesArray){}.swap(alcAllDevicesArray);
        decltype(alcAllDevicesList){}.swap(alcAllDevicesList);
    }
    else
    {
        alcAllDevicesArray = PlaybackFactory->enumerate(BackendType::Playback);
        if constexpr(constexpr auto prefix = GetDevicePrefix(); !prefix.empty())
            std::ranges::for_each(alcAllDevicesArray,
                [prefix](std::string &name) { name.insert(0, prefix); });

        decltype(alcAllDevicesList){}.swap(alcAllDevicesList);
        if(alcAllDevicesArray.empty())
            alcAllDevicesList += '\0';
        else
        {
            std::ranges::for_each(alcAllDevicesArray, [](const std::string_view devname)
            { alcAllDevicesList.append(devname) += '\0'; });
        }
    }
}
void ProbeCaptureDeviceList()
{
    InitConfig();

    auto listlock = std::lock_guard{ListLock};
    if(!CaptureFactory)
    {
        decltype(alcCaptureDeviceArray){}.swap(alcCaptureDeviceArray);
        decltype(alcCaptureDeviceList){}.swap(alcCaptureDeviceList);
    }
    else
    {
        alcCaptureDeviceArray = CaptureFactory->enumerate(BackendType::Capture);
        if constexpr(constexpr auto prefix = GetDevicePrefix(); !prefix.empty())
            std::ranges::for_each(alcCaptureDeviceArray,
                [prefix](std::string &name) { name.insert(0, prefix); });

        decltype(alcCaptureDeviceList){}.swap(alcCaptureDeviceList);
        if(alcCaptureDeviceArray.empty())
            alcCaptureDeviceList += '\0';
        else
        {
            std::ranges::for_each(alcCaptureDeviceArray, [](const std::string_view devname)
            { alcCaptureDeviceList.append(devname) += '\0'; });
        }
    }
}


struct AttributePair { ALCint attribute; ALCint value; };
static_assert(sizeof(AttributePair) == sizeof(int)*2);
auto SpanFromAttributeList(ALCint const *const attribs LIFETIMEBOUND) noexcept
    -> std::span<AttributePair const>
{
    auto attrSpan = std::span<AttributePair const>{};
    if(attribs && *attribs != 0)
    {
        /* NOLINTBEGIN(cppcoreguidelines-pro-bounds-pointer-arithmetic) */
        auto *attrEnd = attribs+2;
        while(*attrEnd != 0)
            attrEnd += 2;
        /* NOLINTEND(cppcoreguidelines-pro-bounds-pointer-arithmetic) */
        /* NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast) */
        attrSpan = {std::launder(reinterpret_cast<AttributePair const*>(attribs)),
            reinterpret_cast<AttributePair const*>(attrEnd)};
        /* NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast) */
    }
    return attrSpan;
}

struct DevFmtPair { DevFmtChannels channels; DevFmtType type; };
auto DecomposeDevFormat(ALenum const format) -> std::optional<DevFmtPair>
{
    struct FormatType {
        ALenum alformat;
        DevFmtPair formatpair;
    };
    static constexpr auto list = std::to_array<FormatType>({
        {AL_FORMAT_MONO8,    {DevFmtChannels::Mono, DevFmtType::UByte}},
        {AL_FORMAT_MONO16,   {DevFmtChannels::Mono, DevFmtType::Short}},
        {AL_FORMAT_MONO_I32, {DevFmtChannels::Mono, DevFmtType::Int}},
        {AL_FORMAT_MONO_FLOAT32, {DevFmtChannels::Mono, DevFmtType::Float}},

        {AL_FORMAT_STEREO8,    {DevFmtChannels::Stereo, DevFmtType::UByte}},
        {AL_FORMAT_STEREO16,   {DevFmtChannels::Stereo, DevFmtType::Short}},
        {AL_FORMAT_STEREO_I32, {DevFmtChannels::Stereo, DevFmtType::Int}},
        {AL_FORMAT_STEREO_FLOAT32, {DevFmtChannels::Stereo, DevFmtType::Float}},

        {AL_FORMAT_QUAD8,    {DevFmtChannels::Quad, DevFmtType::UByte}},
        {AL_FORMAT_QUAD16,   {DevFmtChannels::Quad, DevFmtType::Short}},
        {AL_FORMAT_QUAD32,   {DevFmtChannels::Quad, DevFmtType::Float}},
        {AL_FORMAT_QUAD_I32, {DevFmtChannels::Quad, DevFmtType::Int}},
        {AL_FORMAT_QUAD_FLOAT32, {DevFmtChannels::Quad, DevFmtType::Float}},

        {AL_FORMAT_51CHN8,    {DevFmtChannels::X51, DevFmtType::UByte}},
        {AL_FORMAT_51CHN16,   {DevFmtChannels::X51, DevFmtType::Short}},
        {AL_FORMAT_51CHN32,   {DevFmtChannels::X51, DevFmtType::Float}},
        {AL_FORMAT_51CHN_I32, {DevFmtChannels::X51, DevFmtType::Int}},
        {AL_FORMAT_51CHN_FLOAT32, {DevFmtChannels::X51, DevFmtType::Float}},

        {AL_FORMAT_61CHN8,    {DevFmtChannels::X61, DevFmtType::UByte}},
        {AL_FORMAT_61CHN16,   {DevFmtChannels::X61, DevFmtType::Short}},
        {AL_FORMAT_61CHN32,   {DevFmtChannels::X61, DevFmtType::Float}},
        {AL_FORMAT_61CHN_I32, {DevFmtChannels::X61, DevFmtType::Int}},
        {AL_FORMAT_61CHN_FLOAT32, {DevFmtChannels::X61, DevFmtType::Float}},

        {AL_FORMAT_71CHN8,    {DevFmtChannels::X71, DevFmtType::UByte}},
        {AL_FORMAT_71CHN16,   {DevFmtChannels::X71, DevFmtType::Short}},
        {AL_FORMAT_71CHN32,   {DevFmtChannels::X71, DevFmtType::Float}},
        {AL_FORMAT_71CHN_I32, {DevFmtChannels::X71, DevFmtType::Int}},
        {AL_FORMAT_71CHN_FLOAT32, {DevFmtChannels::X71, DevFmtType::Float}},
    });

    if(const auto item = std::ranges::find(list, format, &FormatType::alformat);
        item != list.end())
        return item->formatpair;
    return std::nullopt;
}

auto DevFmtTypeFromEnum(ALCenum const type) -> std::optional<DevFmtType>
{
    switch(type)
    {
    case ALC_BYTE_SOFT: return DevFmtType::Byte;
    case ALC_UNSIGNED_BYTE_SOFT: return DevFmtType::UByte;
    case ALC_SHORT_SOFT: return DevFmtType::Short;
    case ALC_UNSIGNED_SHORT_SOFT: return DevFmtType::UShort;
    case ALC_INT_SOFT: return DevFmtType::Int;
    case ALC_UNSIGNED_INT_SOFT: return DevFmtType::UInt;
    case ALC_FLOAT_SOFT: return DevFmtType::Float;
    }
    WARN("Unsupported format type: {:#04x}", as_unsigned(type));
    return std::nullopt;
}
auto EnumFromDevFmt(DevFmtType const type) -> ALCenum
{
    switch(type)
    {
    case DevFmtType::Byte: return ALC_BYTE_SOFT;
    case DevFmtType::UByte: return ALC_UNSIGNED_BYTE_SOFT;
    case DevFmtType::Short: return ALC_SHORT_SOFT;
    case DevFmtType::UShort: return ALC_UNSIGNED_SHORT_SOFT;
    case DevFmtType::Int: return ALC_INT_SOFT;
    case DevFmtType::UInt: return ALC_UNSIGNED_INT_SOFT;
    case DevFmtType::Float: return ALC_FLOAT_SOFT;
    }
    throw std::runtime_error{al::format("Invalid DevFmtType: {:#x}", al::to_underlying(type))};
}

auto DevFmtChannelsFromEnum(ALCenum const channels) -> std::optional<DevFmtChannels>
{
    switch(channels)
    {
    case ALC_MONO_SOFT: return DevFmtChannels::Mono;
    case ALC_STEREO_SOFT: return DevFmtChannels::Stereo;
    case ALC_QUAD_SOFT: return DevFmtChannels::Quad;
    case ALC_5POINT1_SOFT: return DevFmtChannels::X51;
    case ALC_6POINT1_SOFT: return DevFmtChannels::X61;
    case ALC_7POINT1_SOFT: return DevFmtChannels::X71;
    case ALC_BFORMAT3D_SOFT: return DevFmtChannels::Ambi3D;
    }
    WARN("Unsupported format channels: {:#04x}", as_unsigned(channels));
    return std::nullopt;
}
auto EnumFromDevFmt(DevFmtChannels const channels) -> ALCenum
{
    switch(channels)
    {
    case DevFmtChannels::Mono: return ALC_MONO_SOFT;
    case DevFmtChannels::Stereo: return ALC_STEREO_SOFT;
    case DevFmtChannels::Quad: return ALC_QUAD_SOFT;
    case DevFmtChannels::X51: return ALC_5POINT1_SOFT;
    case DevFmtChannels::X61: return ALC_6POINT1_SOFT;
    case DevFmtChannels::X71: return ALC_7POINT1_SOFT;
    case DevFmtChannels::Ambi3D: return ALC_BFORMAT3D_SOFT;
    /* FIXME: Shouldn't happen. */
    case DevFmtChannels::X714:
    case DevFmtChannels::X7144:
    case DevFmtChannels::X3D71:
        break;
    }
    throw std::runtime_error{al::format("Invalid DevFmtChannels: {:#x}",
        al::to_underlying(channels))};
}

auto DevAmbiLayoutFromEnum(ALCenum const layout) -> std::optional<DevAmbiLayout>
{
    switch(layout)
    {
    case ALC_FUMA_SOFT: return DevAmbiLayout::FuMa;
    case ALC_ACN_SOFT: return DevAmbiLayout::ACN;
    }
    WARN("Unsupported ambisonic layout: {:#04x}", as_unsigned(layout));
    return std::nullopt;
}
auto EnumFromDevAmbi(DevAmbiLayout const layout) -> ALCenum
{
    switch(layout)
    {
    case DevAmbiLayout::FuMa: return ALC_FUMA_SOFT;
    case DevAmbiLayout::ACN: return ALC_ACN_SOFT;
    }
    throw std::runtime_error{al::format("Invalid DevAmbiLayout: {:#x}",
        al::to_underlying(layout))};
}

auto DevAmbiScalingFromEnum(ALCenum const scaling) -> std::optional<DevAmbiScaling>
{
    switch(scaling)
    {
    case ALC_FUMA_SOFT: return DevAmbiScaling::FuMa;
    case ALC_SN3D_SOFT: return DevAmbiScaling::SN3D;
    case ALC_N3D_SOFT: return DevAmbiScaling::N3D;
    }
    WARN("Unsupported ambisonic scaling: {:#04x}", as_unsigned(scaling));
    return std::nullopt;
}
auto EnumFromDevAmbi(DevAmbiScaling const scaling) -> ALCenum
{
    switch(scaling)
    {
    case DevAmbiScaling::FuMa: return ALC_FUMA_SOFT;
    case DevAmbiScaling::SN3D: return ALC_SN3D_SOFT;
    case DevAmbiScaling::N3D: return ALC_N3D_SOFT;
    }
    throw std::runtime_error{al::format("Invalid DevAmbiScaling: {:#x}",
        al::to_underlying(scaling))};
}


/* Downmixing channel arrays, to map a device format's missing channels to
 * existing ones. Based on what PipeWire does, though simplified.
 */
constexpr auto inv_sqrt2f = gsl::narrow_cast<float>(1.0 / std::numbers::sqrt2);
constexpr auto FrontStereo3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::FrontLeft, .mix=inv_sqrt2f},
    {.channel=Channel::FrontRight, .mix=inv_sqrt2f}});
constexpr auto FrontStereo6dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::FrontLeft, .mix=0.5f}, {.channel=Channel::FrontRight, .mix=0.5f}});
constexpr auto SideStereo3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::SideLeft, .mix=inv_sqrt2f},
    {.channel=Channel::SideRight, .mix=inv_sqrt2f}});
constexpr auto BackStereo3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::BackLeft, .mix=inv_sqrt2f},
    {.channel=Channel::BackRight, .mix=inv_sqrt2f}});
constexpr auto FrontLeft3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::FrontLeft, .mix=inv_sqrt2f}});
constexpr auto FrontRight3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::FrontRight, .mix=inv_sqrt2f}});
constexpr auto SideLeft0dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::SideLeft, .mix=1.0f}});
constexpr auto SideRight0dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::SideRight, .mix=1.0f}});
constexpr auto BackLeft0dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::BackLeft, .mix=1.0f}});
constexpr auto BackRight0dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::BackRight, .mix=1.0f}});
constexpr auto BackCenter3dB = std::to_array<InputRemixMap::TargetMix>({
    {.channel=Channel::BackCenter, .mix=inv_sqrt2f}});

constexpr auto StereoDownmix = std::to_array<InputRemixMap>({
    {.channel=Channel::FrontCenter, .targets=FrontStereo3dB},
    {.channel=Channel::SideLeft,    .targets=FrontLeft3dB},
    {.channel=Channel::SideRight,   .targets=FrontRight3dB},
    {.channel=Channel::BackLeft,    .targets=FrontLeft3dB},
    {.channel=Channel::BackRight,   .targets=FrontRight3dB},
    {.channel=Channel::BackCenter,  .targets=FrontStereo6dB},
});
constexpr auto QuadDownmix = std::to_array<InputRemixMap>({
    {.channel=Channel::FrontCenter, .targets=FrontStereo3dB},
    {.channel=Channel::SideLeft,    .targets=BackLeft0dB},
    {.channel=Channel::SideRight,   .targets=BackRight0dB},
    {.channel=Channel::BackCenter,  .targets=BackStereo3dB},
});
constexpr auto X51Downmix = std::to_array<InputRemixMap>({
    {.channel=Channel::BackLeft,   .targets=SideLeft0dB},
    {.channel=Channel::BackRight,  .targets=SideRight0dB},
    {.channel=Channel::BackCenter, .targets=SideStereo3dB},
});
constexpr auto X61Downmix = std::to_array<InputRemixMap>({
    {.channel=Channel::BackLeft,  .targets=BackCenter3dB},
    {.channel=Channel::BackRight, .targets=BackCenter3dB},
});
constexpr auto X71Downmix = std::to_array<InputRemixMap>({
    {.channel=Channel::BackCenter, .targets=BackStereo3dB},
});


auto CreateDeviceLimiter(al::Device const& device, float const threshold)
    -> std::unique_ptr<Compressor>
{
    auto constexpr flags = Compressor::FlagBits{Compressor::Flags::AutoKnee,
        Compressor::Flags::AutoAttack, Compressor::Flags::AutoRelease,
        Compressor::Flags::AutoPostGain, Compressor::Flags::AutoDeclip};

    return Compressor::Create({
        .NumChans = gsl::narrow<std::uint32_t>(device.RealOut.Buffer.size()),
        .SampleRate = gsl::narrow_cast<float>(device.mSampleRate), .AutoFlags = flags,
        .LookAheadTime = 0.001f, .HoldTime = 0.002f, .PreGainDb = 0.0f,
        .PostGainDb = 0.0f, .ThresholdDb = threshold,
        .Ratio = std::numeric_limits<float>::infinity(), .KneeDb = 0.0f, .AttackTime = 0.02f,
        .ReleaseTime = 0.2f});
}

/**
 * Updates the device's base clock time with however many samples have been
 * done. This is used so frequency changes on the device don't cause the time
 * to jump forward or back. Must not be called while the device is running/
 * mixing.
 */
void UpdateClockBase(al::Device& device)
{
    using std::chrono::duration_cast;

    auto const mixLock = device.getWriteMixLock();

    auto clockBaseSec = device.mClockBaseSec.load(std::memory_order_relaxed);
    auto clockBaseNSec = nanoseconds{device.mClockBaseNSec.load(std::memory_order_relaxed)};
    clockBaseNSec += nanoseconds{seconds{device.mSamplesDone.load(std::memory_order_relaxed)}}
        / device.mSampleRate;

    clockBaseSec += duration_cast<DeviceBase::seconds32>(clockBaseNSec);
    clockBaseNSec %= seconds{1};

    device.mClockBaseSec.store(clockBaseSec, std::memory_order_relaxed);
    device.mClockBaseNSec.store(duration_cast<DeviceBase::nanoseconds32>(clockBaseNSec),
        std::memory_order_relaxed);
    device.mSamplesDone.store(0, std::memory_order_relaxed);
}

/**
 * Updates device parameters according to the attribute list (caller is
 * responsible for holding the list lock).
 */
auto UpdateDeviceParams(al::Device& device, std::span<AttributePair const> const attrList)
    -> ALCenum
{
    if(attrList.empty() && device.Type == DeviceType::Loopback)
    {
        WARN("Missing attributes for loopback device");
        return ALC_INVALID_VALUE;
    }

    auto numMono = device.NumMonoSources;
    auto numStereo = device.NumStereoSources;
    auto numSends = device.NumAuxSends;
    auto stereomode = std::optional<StereoEncoding>{};
    auto optlimit = std::optional<bool>{};
    auto optsrate = std::optional<ALCuint>{};
    auto optchans = std::optional<DevFmtChannels>{};
    auto opttype = std::optional<DevFmtType>{};
    auto optlayout = std::optional<DevAmbiLayout>{};
    auto optscale = std::optional<DevAmbiScaling>{};
    auto period_size = ALCuint{DefaultUpdateSize};
    auto buffer_size = ALCuint{DefaultUpdateSize * DefaultNumUpdates};
    auto hrtf_id = -1;
    auto aorder = ALCuint{0};
    auto numSlots = device.AuxiliaryEffectSlotMax;

    if(device.Type != DeviceType::Loopback)
    {
        /* Get default settings from the user configuration */

        if(auto freqopt = device.configValue<unsigned>({}, "frequency"))
        {
            optsrate = std::clamp<unsigned>(*freqopt, MinOutputRate, MaxOutputRate);

            auto const scale = gsl::narrow_cast<double>(*optsrate) / double{DefaultOutputRate};
            period_size = al::saturating_round<ALCuint>(period_size * scale);
        }

        if(auto persizeopt = device.configValue<unsigned>({}, "period_size"))
            period_size = std::clamp(*persizeopt, 64u, 8192u);
        if(auto numperopt = device.configValue<unsigned>({}, "periods"))
            buffer_size = std::clamp(*numperopt, 2u, 16u) * period_size;
        else
            buffer_size = period_size * ALCuint{DefaultNumUpdates};

        if(auto typeopt = device.configValue<std::string>({}, "sample-type"))
        {
            struct TypeMap {
                std::string_view name;
                DevFmtType type;
            };
            auto constexpr typelist = std::to_array<TypeMap>({
                {.name="int8"sv,    .type=DevFmtType::Byte  },
                {.name="uint8"sv,   .type=DevFmtType::UByte },
                {.name="int16"sv,   .type=DevFmtType::Short },
                {.name="uint16"sv,  .type=DevFmtType::UShort},
                {.name="int32"sv,   .type=DevFmtType::Int   },
                {.name="uint32"sv,  .type=DevFmtType::UInt  },
                {.name="float32"sv, .type=DevFmtType::Float },
            });

            const auto iter = std::ranges::find_if(typelist,
                [svfmt=std::string_view{*typeopt}](std::string_view const entry) -> bool
                { return al::ci_equal(entry, svfmt); }, &TypeMap::name);
            if(iter == typelist.end())
                ERR("Unsupported sample-type: {}", *typeopt);
            else
                opttype = iter->type;
        }
        if(auto const chanopt = device.configValue<std::string>({}, "channels"); chanopt
            and al::ci_nequal(*chanopt, "surround3d71"sv))
        {
            struct ChannelMap {
                std::string_view name;
                DevFmtChannels chans;
                std::uint8_t order;
            };
            auto constexpr chanlist = std::to_array<ChannelMap>({
                {.name="mono"sv,       .chans=DevFmtChannels::Mono,   .order=0},
                {.name="stereo"sv,     .chans=DevFmtChannels::Stereo, .order=0},
                {.name="quad"sv,       .chans=DevFmtChannels::Quad,   .order=0},
                {.name="surround51"sv, .chans=DevFmtChannels::X51,    .order=0},
                {.name="surround61"sv, .chans=DevFmtChannels::X61,    .order=0},
                {.name="surround71"sv, .chans=DevFmtChannels::X71,    .order=0},
                {.name="3d71"sv,         .chans=DevFmtChannels::X3D71, .order=0},
                {.name="surround714"sv,  .chans=DevFmtChannels::X714,  .order=0},
                {.name="surround7144"sv, .chans=DevFmtChannels::X7144, .order=0},
                {.name="ambi1"sv, .chans=DevFmtChannels::Ambi3D, .order=1},
                {.name="ambi2"sv, .chans=DevFmtChannels::Ambi3D, .order=2},
                {.name="ambi3"sv, .chans=DevFmtChannels::Ambi3D, .order=3},
                {.name="ambi4"sv, .chans=DevFmtChannels::Ambi3D, .order=4},
                {.name="surround51rear"sv, .chans=DevFmtChannels::X51, .order=0},
            });

            const auto iter = std::ranges::find_if(chanlist,
                [svfmt=std::string_view{*chanopt}](std::string_view const entry) -> bool
                { return al::ci_equal(entry, svfmt); }, &ChannelMap::name);
            if(iter == chanlist.end())
                ERR("Unsupported channels: {}", *chanopt);
            else
            {
                optchans = iter->chans;
                aorder = iter->order;
            }
        }
        else if(chanopt)
        {
            ERR("Channels setting {} is deprecated;", *chanopt);
            ERR("  If you mean 7.1 surround sound, please use \"surround71\"");
            ERR("  Otherwise, if 3D7.1 specifically is set up correctly, please use \"3d71\"");
        }
        if(auto ambiopt = device.configValue<std::string>({}, "ambi-format"sv))
        {
            struct FormatMap {
                std::string_view name;
                DevAmbiLayout layout;
                DevAmbiScaling scaling;
            };
            auto constexpr ambimap = std::to_array<FormatMap>({
                {.name="fuma"sv, .layout=DevAmbiLayout::FuMa, .scaling=DevAmbiScaling::FuMa},
                {.name="anc+fuma"sv, .layout=DevAmbiLayout::ACN, .scaling=DevAmbiScaling::FuMa},
                {.name="ambix"sv, .layout=DevAmbiLayout::ACN, .scaling=DevAmbiScaling::SN3D},
                {.name="acn+sn3d"sv, .layout=DevAmbiLayout::ACN, .scaling=DevAmbiScaling::SN3D},
                {.name="acn+n3d"sv, .layout=DevAmbiLayout::ACN, .scaling=DevAmbiScaling::N3D},
            });

            auto const iter = std::ranges::find_if(ambimap,
                [svfmt=std::string_view{*ambiopt}](std::string_view const entry) -> bool
                { return al::ci_equal(entry, svfmt); }, &FormatMap::name);
            if(iter == ambimap.end())
                ERR("Unsupported ambi-format: {}", *ambiopt);
            else
            {
                optlayout = iter->layout;
                optscale = iter->scaling;
            }
        }

        if(aorder > 3 && (optlayout == DevAmbiLayout::FuMa || optscale == DevAmbiScaling::FuMa))
        {
            ERR("FuMa unsupported with {}{} order ambisonics", aorder, GetCounterSuffix(aorder));
            optlayout = DevAmbiLayout::Default;
            optscale = DevAmbiScaling::Default;
        }

        if(auto hrtfopt = device.configValue<std::string>({}, "hrtf"sv))
        {
            WARN("general/hrtf is deprecated, please use stereo-encoding instead");

            if(al::ci_equal(*hrtfopt, "true"sv))
                stereomode = StereoEncoding::Hrtf;
            else if(al::ci_equal(*hrtfopt, "false"sv))
            {
                if(!stereomode || *stereomode == StereoEncoding::Hrtf)
                    stereomode = StereoEncoding::Default;
            }
            else if(al::ci_nequal(*hrtfopt, "auto"sv))
                ERR("Unexpected hrtf value: {}", *hrtfopt);
        }
    }

    if(auto encopt = device.configValue<std::string>({}, "stereo-encoding"sv))
    {
        if(al::ci_equal(*encopt, "basic"sv) or al::ci_equal(*encopt, "panpot"sv))
            stereomode = StereoEncoding::Basic;
        else if(al::ci_equal(*encopt, "uhj"sv))
            stereomode = StereoEncoding::Uhj;
        else if(al::ci_equal(*encopt, "tsme"sv))
            stereomode = StereoEncoding::Tsme;
        else if(al::ci_equal(*encopt, "hrtf"sv))
            stereomode = StereoEncoding::Hrtf;
        else
            ERR("Unexpected stereo-encoding: {}", *encopt);
    }

    // Check for app-specified attributes
    if(!attrList.empty())
    {
        auto outmode = ALenum{ALC_ANY_SOFT};
        auto opthrtf = std::optional<bool>{};
        auto freqAttr = int{};

        for(auto const [attrparam, attrvalue] : attrList)
        {
#define ATTRIBUTE(a) a: TRACE("{} = {}", #a, attrvalue);
#define ATTRIBUTE_HEX(a) a: TRACE("{} = {:#x}", #a, as_unsigned(attrvalue));
            switch(attrparam)
            {
            case ATTRIBUTE_HEX(ALC_FORMAT_CHANNELS_SOFT)
                if(device.Type == DeviceType::Loopback)
                    optchans = DevFmtChannelsFromEnum(attrvalue);
                break;

            case ATTRIBUTE_HEX(ALC_FORMAT_TYPE_SOFT)
                if(device.Type == DeviceType::Loopback)
                    opttype = DevFmtTypeFromEnum(attrvalue);
                break;

            case ATTRIBUTE(ALC_FREQUENCY)
                freqAttr = attrvalue;
                break;

            case ATTRIBUTE_HEX(ALC_AMBISONIC_LAYOUT_SOFT)
                if(device.Type == DeviceType::Loopback)
                    optlayout = DevAmbiLayoutFromEnum(attrvalue);
                break;

            case ATTRIBUTE_HEX(ALC_AMBISONIC_SCALING_SOFT)
                if(device.Type == DeviceType::Loopback)
                    optscale = DevAmbiScalingFromEnum(attrvalue);
                break;

            case ATTRIBUTE(ALC_AMBISONIC_ORDER_SOFT)
                if(device.Type == DeviceType::Loopback)
                    aorder = gsl::narrow_cast<ALCuint>(attrvalue);
                break;

            case ATTRIBUTE(ALC_MONO_SOURCES)
                numMono = al::saturating_cast<ALCuint>(attrvalue);
                break;

            case ATTRIBUTE(ALC_STEREO_SOURCES)
                numStereo = al::saturating_cast<ALCuint>(attrvalue);
                break;

            case ATTRIBUTE(ALC_MAX_AUXILIARY_SENDS)
                numSends = al::saturating_cast<ALCuint>(std::min<ALCint>(attrvalue, MaxSendCount));
                break;

            case ATTRIBUTE(ALC_HRTF_SOFT)
                if(attrvalue == ALC_FALSE)
                    opthrtf = false;
                else if(attrvalue == ALC_TRUE)
                    opthrtf = true;
                else if(attrvalue == ALC_DONT_CARE_SOFT)
                    opthrtf = std::nullopt;
                break;

            case ATTRIBUTE(ALC_HRTF_ID_SOFT)
                hrtf_id = attrvalue;
                break;

            case ATTRIBUTE(ALC_OUTPUT_LIMITER_SOFT)
                if(attrvalue == ALC_FALSE)
                    optlimit = false;
                else if(attrvalue == ALC_TRUE)
                    optlimit = true;
                else if(attrvalue == ALC_DONT_CARE_SOFT)
                    optlimit = std::nullopt;
                break;

            case ATTRIBUTE_HEX(ALC_OUTPUT_MODE_SOFT)
                outmode = attrvalue;
                break;

            case ATTRIBUTE_HEX(ALC_CONTEXT_FLAGS_EXT)
                /* Handled in alcCreateContext */
                break;

            case ATTRIBUTE(ALC_REFRESH)
                /* Ignored attribute */
                break;

            case ATTRIBUTE(ALC_SYNC)
                /* Ignored attribute */
                break;

            case ATTRIBUTE(ALC_AUXILIARY_EFFECT_SLOTS_SOFT)
                numSlots = al::saturating_cast<ALCuint>(attrvalue);
                break;

            default:
                TRACE("{:#06x} = {} ({:#x})", as_unsigned(attrparam), attrvalue,
                    as_unsigned(attrvalue));
                break;
            }
#undef ATTRIBUTE_HEX
#undef ATTRIBUTE
        }

        if(device.Type == DeviceType::Loopback)
        {
            if(!optchans || !opttype)
                return ALC_INVALID_VALUE;
            if(freqAttr < int{MinOutputRate} || freqAttr > int{MaxOutputRate})
                return ALC_INVALID_VALUE;
            if(*optchans == DevFmtChannels::Ambi3D)
            {
                if(!optlayout || !optscale)
                    return ALC_INVALID_VALUE;
                if(aorder < 1 || aorder > MaxAmbiOrder)
                    return ALC_INVALID_VALUE;
                if((*optlayout == DevAmbiLayout::FuMa || *optscale == DevAmbiScaling::FuMa)
                    && aorder > 3)
                    return ALC_INVALID_VALUE;
            }
            else if(*optchans == DevFmtChannels::Stereo)
            {
                if(opthrtf)
                {
                    if(*opthrtf)
                        stereomode = StereoEncoding::Hrtf;
                    else
                    {
                        if(stereomode.value_or(StereoEncoding::Hrtf) == StereoEncoding::Hrtf)
                            stereomode = StereoEncoding::Default;
                    }
                }

                if(outmode == ALC_STEREO_BASIC_SOFT)
                    stereomode = StereoEncoding::Basic;
                else if(outmode == ALC_STEREO_UHJ_SOFT)
                    stereomode = StereoEncoding::Uhj;
                else if(outmode == ALC_STEREO_HRTF_SOFT)
                    stereomode = StereoEncoding::Hrtf;
            }
            optsrate = gsl::narrow<ALCuint>(freqAttr);
        }
        else
        {
            if(opthrtf)
            {
                if(*opthrtf)
                    stereomode = StereoEncoding::Hrtf;
                else
                {
                    if(stereomode.value_or(StereoEncoding::Hrtf) == StereoEncoding::Hrtf)
                        stereomode = StereoEncoding::Default;
                }
            }

            if(outmode != ALC_ANY_SOFT)
            {
                using OutputMode = al::Device::OutputMode;
                switch(OutputMode{outmode})
                {
                case OutputMode::Any: break;
                case OutputMode::Mono: optchans = DevFmtChannels::Mono; break;
                case OutputMode::Stereo: optchans = DevFmtChannels::Stereo; break;
                case OutputMode::StereoBasic:
                    optchans = DevFmtChannels::Stereo;
                    stereomode = StereoEncoding::Basic;
                    break;
                case OutputMode::Uhj2:
                    optchans = DevFmtChannels::Stereo;
                    stereomode = StereoEncoding::Uhj;
                    break;
                case OutputMode::Hrtf:
                    optchans = DevFmtChannels::Stereo;
                    stereomode = StereoEncoding::Hrtf;
                    break;
                case OutputMode::Quad: optchans = DevFmtChannels::Quad; break;
                case OutputMode::X51: optchans = DevFmtChannels::X51; break;
                case OutputMode::X61: optchans = DevFmtChannels::X61; break;
                case OutputMode::X71: optchans = DevFmtChannels::X71; break;
                }
            }

            if(freqAttr > 0)
            {
                auto oldrate = optsrate.value_or(DefaultOutputRate);
                freqAttr = std::clamp<int>(freqAttr, MinOutputRate, MaxOutputRate);

                const auto scale = gsl::narrow_cast<double>(freqAttr) / oldrate;
                period_size = al::saturating_round<ALCuint>(period_size * scale);
                buffer_size = al::saturating_round<ALCuint>(buffer_size * scale);
                optsrate = gsl::narrow<ALCuint>(freqAttr);
            }
        }

        /* If a context is already running on the device, stop playback so the
         * device attributes can be updated.
         */
        if(device.mDeviceState == DeviceState::Playing)
        {
            device.Backend->stop();
            device.mDeviceState = DeviceState::Unprepared;
        }

        UpdateClockBase(device);
    }

    if(device.mDeviceState == DeviceState::Playing)
        return ALC_NO_ERROR;

    device.mDeviceState = DeviceState::Unprepared;
    device.AvgSpeakerDist = 0.0f;
    device.mNFCtrlFilter = NfcFilter{};
    device.mPostProcess.emplace<std::monostate>();

    device.Limiter = nullptr;
    device.ChannelDelays = nullptr;

    device.HrtfAccumData.fill(f32x2{});

    device.Dry.AmbiMap.fill(BFChannelConfig{});
    device.Dry.Buffer = {};
    device.NumChannelsPerOrder.fill(0u);
    device.RealOut.RemixMap = {};
    device.RealOut.ChannelIndex.fill(InvalidChannelIndex);
    device.RealOut.Buffer = {};
    device.MixBuffer.clear();
    device.MixBuffer.shrink_to_fit();

    UpdateClockBase(device);
    device.FixedLatency = nanoseconds::zero();

    device.DitherDepth = 0.0f;
    device.DitherSeed = DitherRNGSeed;

    device.mHrtfStatus = ALC_HRTF_DISABLED_SOFT;

    /*************************************************************************
     * Update device format request
     */

    if(device.Type == DeviceType::Loopback)
    {
        device.mSampleRate = *optsrate;
        device.FmtChans = *optchans;
        device.FmtType = *opttype;
        if(device.FmtChans == DevFmtChannels::Ambi3D)
        {
            device.mAmbiOrder = aorder;
            device.mAmbiLayout = *optlayout;
            device.mAmbiScale = *optscale;
        }
        device.mFlags.set(DeviceFlag::FrequencyRequest).set(DeviceFlag::ChannelsRequest)
            .set(DeviceFlag::SampleTypeRequest);
    }
    else
    {
        device.FmtType = opttype.value_or(DevFmtType::Default);
        device.FmtChans = optchans.value_or(DevFmtChannels::Default);
        device.mAmbiOrder = 0;
        device.mBufferSize = buffer_size;
        device.mUpdateSize = period_size;
        device.mSampleRate = optsrate.value_or(DefaultOutputRate);
        device.mFlags.set(DeviceFlag::FrequencyRequest, optsrate.has_value())
            .set(DeviceFlag::ChannelsRequest, optchans.has_value())
            .set(DeviceFlag::SampleTypeRequest, opttype.has_value());

        if(device.FmtChans == DevFmtChannels::Ambi3D)
        {
            device.mAmbiOrder = std::clamp(aorder, 1u, ALCuint{MaxAmbiOrder});
            device.mAmbiLayout = optlayout.value_or(DevAmbiLayout::Default);
            device.mAmbiScale = optscale.value_or(DevAmbiScaling::Default);
            if(device.mAmbiOrder > 3
                && (device.mAmbiLayout == DevAmbiLayout::FuMa
                    || device.mAmbiScale == DevAmbiScaling::FuMa))
            {
                ERR("FuMa is incompatible with {}{} order ambisonics (up to 3rd order only)",
                    device.mAmbiOrder, GetCounterSuffix(device.mAmbiOrder));
                device.mAmbiOrder = 3;
            }
        }
    }

    TRACE("Pre-reset: {}{}, {}{}, {}{}hz, {} / {} buffer",
        device.mFlags.test(DeviceFlag::ChannelsRequest) ? "*" : "",
        DevFmtChannelsString(device.FmtChans),
        device.mFlags.test(DeviceFlag::SampleTypeRequest) ? "*" : "",
        DevFmtTypeString(device.FmtType),
        device.mFlags.test(DeviceFlag::FrequencyRequest) ? "*" : "", device.mSampleRate,
        device.mUpdateSize, device.mBufferSize);

    const auto oldFreq = device.mSampleRate;
    const auto oldChans = device.FmtChans;
    const auto oldType = device.FmtType;
    try {
        if(auto *const backend = device.Backend.get(); !backend->reset())
            throw al::backend_exception{al::backend_error::DeviceError, "Device reset failure"};
    }
    catch(std::exception &e) {
        ERR("Device error: {}", e.what());
        device.handleDisconnect("{}", e.what());
        return ALC_INVALID_DEVICE;
    }

    if(device.FmtChans != oldChans && device.mFlags.test(DeviceFlag::ChannelsRequest))
    {
        ERR("Failed to set {}, got {} instead", DevFmtChannelsString(oldChans),
            DevFmtChannelsString(device.FmtChans));
        device.mFlags.reset(DeviceFlag::ChannelsRequest);
    }
    if(device.FmtType != oldType && device.mFlags.test(DeviceFlag::SampleTypeRequest))
    {
        ERR("Failed to set {}, got {} instead", DevFmtTypeString(oldType),
            DevFmtTypeString(device.FmtType));
        device.mFlags.reset(DeviceFlag::SampleTypeRequest);
    }
    if(device.mSampleRate != oldFreq && device.mFlags.test(DeviceFlag::FrequencyRequest))
    {
        WARN("Failed to set {}hz, got {}hz instead", oldFreq, device.mSampleRate);
        device.mFlags.reset(DeviceFlag::FrequencyRequest);
    }

    TRACE("Post-reset: {}, {}, {}hz, {} / {} buffer",
        DevFmtChannelsString(device.FmtChans), DevFmtTypeString(device.FmtType),
        device.mSampleRate, device.mUpdateSize, device.mBufferSize);

    if(device.Type != DeviceType::Loopback)
    {
        if(auto modeopt = device.configValue<std::string>({}, "stereo-mode"))
        {
            if(al::ci_equal(*modeopt, "headphones"sv))
                device.mFlags.set(DeviceFlag::DirectEar);
            else if(al::ci_equal(*modeopt, "speakers"sv))
                device.mFlags.reset(DeviceFlag::DirectEar);
            else if(al::ci_nequal(*modeopt, "auto"sv))
                ERR("Unexpected stereo-mode: {}", *modeopt);
        }
    }

    aluInitRenderer(device, hrtf_id, stereomode);

    /* Calculate the max number of sources, and split them between the mono and
     * stereo count given the requested number of stereo sources.
     */
    if(auto srcsopt = device.configValue<unsigned>({}, "sources"sv))
    {
        if(*srcsopt <= 0) numMono = 256;
        else numMono = std::max(*srcsopt, 16u);
    }
    else
    {
        numMono = std::min(numMono, std::numeric_limits<int>::max()-numStereo);
        numMono = std::max(numMono+numStereo, 256u);
    }
    numStereo = std::min(numStereo, numMono);
    numMono -= numStereo;
    device.SourcesMax = numMono + numStereo;
    device.NumMonoSources = numMono;
    device.NumStereoSources = numStereo;

    if(auto const sendsopt = device.configValue<unsigned>({}, "sends"sv))
        numSends = std::min(numSends, std::clamp(*sendsopt, 0u, unsigned{MaxSendCount}));
    device.NumAuxSends = numSends;

    if(auto const slotsopt = device.configValue<unsigned>({}, "slots"sv); slotsopt.value_or(0) > 0)
        numSlots = std::min(*slotsopt, unsigned{std::numeric_limits<int>::max()});
    device.AuxiliaryEffectSlotMax = numSlots;

    TRACE("Max sources: {} ({} + {}), effect slots: {}, sends: {}",
        device.SourcesMax, device.NumMonoSources, device.NumStereoSources,
        device.AuxiliaryEffectSlotMax, device.NumAuxSends);

    switch(device.FmtChans)
    {
    case DevFmtChannels::Mono: break;
    case DevFmtChannels::Stereo:
        if(!std::holds_alternative<UhjPostProcess>(device.mPostProcess))
            device.RealOut.RemixMap = StereoDownmix;
        break;
    case DevFmtChannels::Quad: device.RealOut.RemixMap = QuadDownmix; break;
    case DevFmtChannels::X51: device.RealOut.RemixMap = X51Downmix; break;
    case DevFmtChannels::X61: device.RealOut.RemixMap = X61Downmix; break;
    case DevFmtChannels::X71: device.RealOut.RemixMap = X71Downmix; break;
    case DevFmtChannels::X714: device.RealOut.RemixMap = X71Downmix; break;
    case DevFmtChannels::X7144: device.RealOut.RemixMap = X71Downmix; break;
    case DevFmtChannels::X3D71: device.RealOut.RemixMap = X51Downmix; break;
    case DevFmtChannels::Ambi3D: break;
    }

    auto sample_delay = std::visit(overloaded {
        [](std::monostate const&) { return 0_uz; },
        [](AmbiDecPostProcess const&) { return 0_uz; },
        [](HrtfPostProcess const&) { return 0_uz; },
        [](UhjPostProcess const &pp) { return pp.mUhjEncoder->getDelay(); },
        [](TsmePostProcess const &pp) { return pp.mTsmeEncoder->getDelay(); },
        [](StablizerPostProcess const&) { return 0_uz; },
        [](Bs2bPostProcess const&) { return 0_uz; },
    }, device.mPostProcess);

    if(device.configValue<bool>({}, "dither"sv).value_or(true))
    {
        auto depth = device.configValue<int>({}, "dither-depth"sv).value_or(0);
        if(depth <= 0)
        {
            switch(device.FmtType)
            {
            case DevFmtType::Byte:
            case DevFmtType::UByte:
                depth = 8;
                break;
            case DevFmtType::Short:
            case DevFmtType::UShort:
                depth = 16;
                break;
            case DevFmtType::Int:
            case DevFmtType::UInt:
            case DevFmtType::Float:
                break;
            }
        }

        if(depth > 0)
        {
            depth = std::clamp(depth, 2, 24);
            device.DitherDepth = gsl::narrow_cast<float>(1 << (depth-1));
        }
    }
    if(!(device.DitherDepth > 0.0f))
        TRACE("Dithering disabled");
    else
        TRACE("Dithering enabled ({}-bit, {:g})",
            al::saturating_round<int>(std::log2(device.DitherDepth))+1, device.DitherDepth);

    if(!optlimit)
        optlimit = device.configValue<bool>({}, "output-limiter");

    /* If the gain limiter is unset, use the limiter for integer-based output
     * (where samples must be clamped), and don't for floating-point (which can
     * take unclamped samples).
     */
    if(!optlimit)
    {
        switch(device.FmtType)
        {
        case DevFmtType::Byte:
        case DevFmtType::UByte:
        case DevFmtType::Short:
        case DevFmtType::UShort:
        case DevFmtType::Int:
        case DevFmtType::UInt:
            optlimit = true;
            break;
        case DevFmtType::Float:
            break;
        }
    }
    if(!optlimit.value_or(false))
        TRACE("Output limiter disabled");
    else
    {
        auto thrshld = 1.0f;
        switch(device.FmtType)
        {
        case DevFmtType::Byte:
        case DevFmtType::UByte:
            thrshld = 127.0f / 128.0f;
            break;
        case DevFmtType::Short:
        case DevFmtType::UShort:
            thrshld = 32767.0f / 32768.0f;
            break;
        case DevFmtType::Int:
        case DevFmtType::UInt:
        case DevFmtType::Float:
            break;
        }
        if(device.DitherDepth > 0.0f)
            thrshld -= 1.0f / device.DitherDepth;

        const auto thrshld_dB = std::log10(thrshld) * 20.0f;
        auto limiter = CreateDeviceLimiter(device, thrshld_dB);

        sample_delay += limiter->getLookAhead();
        device.Limiter = std::move(limiter);
        TRACE("Output limiter enabled, {:.4f}dB limit", thrshld_dB);
    }

    /* Convert the sample delay from samples to nanosamples to nanoseconds. */
    sample_delay = std::min(sample_delay, std::size_t{std::numeric_limits<std::int32_t>::max()});
    device.FixedLatency += nanoseconds{seconds{sample_delay}} / device.mSampleRate;
    TRACE("Fixed device latency: {}ns", device.FixedLatency.count());

    auto mixer_mode = FPUCtl{};
    std::ranges::for_each(*device.mContexts.load(), [&device](ContextBase *ctxbase)
    {
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast) */
        auto& context = *static_cast<al::Context*>(ctxbase);

        auto proplock = std::unique_lock{context.mPropLock};
        auto slotlock = std::unique_lock{context.mEffectSlotLock};

        /* Remove unused effect slot clusters. */
        auto slotcluster_rem = std::ranges::remove_if(context.mEffectSlotClusters,
            [](ContextBase::EffectSlotCluster const& clusterptr) -> bool
        {
            return std::ranges::none_of(*clusterptr, &EffectSlotBase::InUse);
        });
        context.mEffectSlotClusters.erase(slotcluster_rem.begin(), slotcluster_rem.end());

        /* Free all wet buffers. Any in use will be reallocated with an updated
         * configuration in aluInitEffectPanning.
         */
        std::ranges::for_each(context.mEffectSlotClusters
            | std::views::transform(al::dereference{})
            | std::views::join, [](EffectSlotBase &slot)
        {
            slot.mWetBuffer.clear();
            slot.mWetBuffer.shrink_to_fit();
            slot.Wet.Buffer = {};
        });

        if(auto* slot = context.mDefaultSlot.get())
        {
            auto& slotbase = *slot->mSlot;
            aluInitEffectPanning(slotbase, device.mAmbiOrder);

            if(auto *props = slotbase.Update.exchange(nullptr, std::memory_order_relaxed))
                AtomicReplaceHead(context.mFreeEffectSlotProps, props);

            auto *state = slot->mEffect.State.get();
            state->mOutTarget = device.Dry.Buffer;
            state->deviceUpdate(&device, slot->mBuffer.get());
            slot->mPropsDirty = true;
        }

        if(auto *curarray = context.mActiveAuxSlots.load(std::memory_order_relaxed))
            std::ranges::fill(*curarray | std::views::drop(curarray->size()>>1), nullptr);
        std::ranges::for_each(context.mEffectSlotList,
            [&device, &context](EffectSlotSubList& sublist)
        {
            auto usemask = ~sublist.mFreeMask;
            while(usemask != 0)
            {
                const auto idx = as_unsigned(std::countr_zero(usemask));
                auto &slot = (*sublist.mEffectSlots)[idx];
                usemask &= ~(std::uint64_t{1} << idx);

                auto& slotbase = *slot.mSlot;
                aluInitEffectPanning(slotbase, device.mAmbiOrder);

                if(auto *props = slotbase.Update.exchange(nullptr, std::memory_order_relaxed))
                    AtomicReplaceHead(context.mFreeEffectSlotProps, props);

                auto &state = *slot.mEffect.State;
                state.mOutTarget = device.Dry.Buffer;
                state.deviceUpdate(&device, slot.mBuffer.get());
                slot.mPropsDirty = true;
            }
        });

        /* Clear all effect slot props to let them get allocated again. */
        context.mEffectSlotPropClusters.clear();
        context.mFreeEffectSlotProps.store(nullptr, std::memory_order_relaxed);
        slotlock.unlock();

        auto srclock = std::unique_lock{context.mSourceLock};
        const auto num_sends = device.NumAuxSends;
        std::ranges::for_each(context.mSourceList, [num_sends](SourceSubList& sublist)
        {
            auto usemask = ~sublist.mFreeMask;
            while(usemask != 0)
            {
                const auto idx = as_unsigned(std::countr_zero(usemask));
                auto &source = (*sublist.mSources)[idx];
                usemask &= ~(std::uint64_t{1} << idx);

                const auto sendrange = source.mSend | std::views::drop(num_sends);
                std::ranges::fill(sendrange, al::Source::SendData{.mSlot={}, .mGain=1.0f,
                    .mGainHF=1.0f, .mHFReference=LowPassFreqRef,
                    .mGainLF=1.0f, .mLFReference=HighPassFreqRef});

                source.mPropsDirty = true;
            }
        });

        std::ranges::for_each(context.getVoicesSpan(), [&device, num_sends, &context](Voice* voice)
        {
            /* Clear extraneous property set sends. */
            std::ranges::fill(voice->mProps.Send | std::views::drop(num_sends),
                VoiceProps::SendData{});

            std::ranges::fill(voice->mSend | std::views::drop(num_sends), Voice::TargetData{});
            for(auto &chan : voice->mChans)
                std::ranges::fill(chan.mWetParams | std::views::drop(num_sends), SendParams{});

            if(auto *props = voice->mUpdate.exchange(nullptr, std::memory_order_relaxed))
                AtomicReplaceHead(context.mFreeVoiceProps, props);

            /* Force the voice to "Stopped" if it was stopping. */
            auto vstate = Voice::Stopping;
            voice->mPlayState.compare_exchange_strong(vstate, Voice::Stopped,
                std::memory_order_acquire, std::memory_order_acquire);
            if(voice->mSourceID.load(std::memory_order_relaxed) == 0u)
                return;

            voice->prepare(&device);
        });

        /* Clear all voice props to let them get allocated again. */
        context.mFreeVoiceProps.store(nullptr, std::memory_order_relaxed);
        context.mVoicePropClusters.clear();
        srclock.unlock();

        context.mPropsDirty = false;
        UpdateContextProps(context);
        UpdateAllEffectSlotProps(context);
        UpdateAllSourceProps(context);
    });
    mixer_mode.leave();

    device.mDeviceState = DeviceState::Configured;
    if(!device.mFlags.test(DeviceFlag::DevicePaused))
    {
        try {
            auto backend = device.Backend.get();
            backend->start();
            device.mDeviceState = DeviceState::Playing;
        }
        catch(al::backend_exception& e) {
            ERR("{}", e.what());
            device.handleDisconnect("{}", e.what());
            return ALC_INVALID_DEVICE;
        }
        TRACE("Post-start: {}, {}, {}hz, {} / {} buffer",
            DevFmtChannelsString(device.FmtChans), DevFmtTypeString(device.FmtType),
            device.mSampleRate, device.mUpdateSize, device.mBufferSize);
    }

    return ALC_NO_ERROR;
}

/**
 * Updates device parameters as above, and also first clears the disconnected
 * status, if set.
 */
auto ResetDeviceParams(al::Device& device, const std::span<const AttributePair> attrList) -> bool
{
    /* If the device was disconnected, reset it since we're opened anew. */
    if(!device.Connected.load(std::memory_order_relaxed))
    {
        /* Make sure disconnection is finished before continuing on. */
        device.waitForCurrentMix();

        std::ranges::for_each(*device.mContexts.load(std::memory_order_acquire),
            [](ContextBase *ctxbase)
        {
            /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-static-cast-downcast) */
            auto const ctx = gsl::make_not_null(static_cast<al::Context*>(ctxbase));
            if(!ctx->mStopVoicesOnDisconnect.load(std::memory_order_acquire))
                return;

            /* Clear any pending voice changes and reallocate voices to get a
             * clean restart.
             */
            auto srclock = std::lock_guard{ctx->mSourceLock};
            auto *vchg = ctx->mCurrentVoiceChange.load(std::memory_order_acquire);
            while(auto *next = vchg->mNext.load(std::memory_order_acquire))
                vchg = next;
            ctx->mCurrentVoiceChange.store(vchg, std::memory_order_release);

            ctx->mVoicePropClusters.clear();
            ctx->mFreeVoiceProps.store(nullptr, std::memory_order_relaxed);

            ctx->mVoiceClusters.clear();
            ctx->allocVoices(std::max(256_uz,
                ctx->mActiveVoiceCount.load(std::memory_order_relaxed)));
        });

        device.Connected.store(true);
    }

    auto const err = UpdateDeviceParams(device, attrList);
    if(err == ALC_NO_ERROR) [[likely]]
        return ALC_TRUE;

    device.setError(err);
    return ALC_FALSE;
}


/**
 * Checks if the given device is a valid handle, returning a new reference to
 * it or setting the global error state and throwing an exception.
 */
auto VerifyDevice(ALCdevice *device) -> gsl::not_null<DeviceRef>
{
    auto listlock = std::lock_guard{ListLock};
    const auto iter = std::ranges::lower_bound(DeviceList, device);
    if(iter != DeviceList.end() && *iter == device)
    {
        (*iter)->inc_ref();
        return gsl::make_not_null(DeviceRef{*iter});
    }
    al::Device::SetGlobalError(ALC_INVALID_DEVICE);
    throw al::base_exception{al::assign_result{[&] {
        return al::format("Invalid device handle {}", voidp{device});
    }}};
}


/**
 * Checks if the given context is a valid handle, returning a new reference to
 * it or setting the global error state and throwing an exception.
 */
auto VerifyContext(ALCcontext *context) -> gsl::not_null<ContextRef>
{
    auto listlock = std::lock_guard{ListLock};
    const auto iter = std::ranges::lower_bound(ContextList, context);
    if(iter != ContextList.end() && *iter == context)
    {
        (*iter)->inc_ref();
        return gsl::make_not_null(ContextRef{*iter});
    }
    al::Device::SetGlobalError(ALC_INVALID_CONTEXT);
    throw al::base_exception{
        al::assign_result{[&] { return al::format("Invalid context handle {}", voidp{context}); }}
    };
}

} // namespace

FORCE_ALIGN void ALC_APIENTRY alsoft_set_log_callback(LPALSOFTLOGCALLBACK callback, void *userptr) noexcept
{
    al_set_log_callback(callback, userptr);
}

/** Returns a new reference to the currently active context for this thread. */
ContextRef GetContextRef() noexcept
{
    auto *context = al::Context::getThreadContext();
    if(context)
        context->inc_ref();
    else
    {
        while(al::Context::sGlobalContextLock.exchange(true, std::memory_order_acquire)) {
            /* Wait to make sure another thread isn't trying to change the
             * current context and bring its refcount to 0.
             */
        }
        context = al::Context::sGlobalContext.load(std::memory_order_acquire);
        if(context) [[likely]] context->inc_ref();
        al::Context::sGlobalContextLock.store(false, std::memory_order_release);
    }
    return ContextRef{context};
}

/************************************************
 * Standard ALC functions
 ************************************************/

ALC_API ALCenum ALC_APIENTRY alcGetError(ALCdevice *device) noexcept
{
    if(!gProcessRunning)
        return ALC_INVALID_DEVICE;

    if(!device)
        return al::Device::sLastGlobalError.exchange(ALC_NO_ERROR);
    try {
        return VerifyDevice(device)->mLastError.exchange(ALC_NO_ERROR);
    }
    catch(al::base_exception&) {
        /* Will return ALC_INVALID_DEVICE. */
        return al::Device::sLastGlobalError.exchange(ALC_NO_ERROR);
    }
}
DefineFuncAlias(alcGetError)


ALC_API void ALC_APIENTRY alcSuspendContext(ALCcontext *context) noexcept
try {
    auto ctx = VerifyContext(context);
    if(ctx->mContextFlags.test(ContextFlags::DebugBit)) [[unlikely]]
        ctx->debugMessage(DebugSource::API, DebugType::Portability, 0, DebugSeverity::Medium,
            "alcSuspendContext behavior is not portable -- some implementations suspend all "
            "rendering, some only defer property changes, and some are completely no-op; consider "
            "using alcDevicePauseSOFT to suspend all rendering, or alDeferUpdatesSOFT to only "
            "defer property changes");

    if(SuspendDefers)
    {
        auto proplock = std::lock_guard{ctx->mPropLock};
        ctx->deferUpdates();
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcSuspendContext)

ALC_API void ALC_APIENTRY alcProcessContext(ALCcontext *context) noexcept
try {
    auto ctx = VerifyContext(context);
    if(ctx->mContextFlags.test(ContextFlags::DebugBit)) [[unlikely]]
        ctx->debugMessage(DebugSource::API, DebugType::Portability, 1, DebugSeverity::Medium,
            "alcProcessContext behavior is not portable -- some implementations resume rendering, "
            "some apply deferred property changes, and some are completely no-op; consider using "
            "alcDeviceResumeSOFT to resume rendering, or alProcessUpdatesSOFT to apply deferred "
            "property changes");

    if(SuspendDefers)
    {
        auto proplock = std::lock_guard{ctx->mPropLock};
        ctx->processUpdates();
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcProcessContext)


ALC_API auto ALC_APIENTRY alcGetString(ALCdevice *Device, ALCenum param) noexcept -> const ALCchar*
try {
    switch(param)
    {
    case ALC_NO_ERROR: return GetNoErrorString().c_str();
    case ALC_INVALID_ENUM: return GetInvalidEnumString().c_str();
    case ALC_INVALID_VALUE: return GetInvalidValueString().c_str();
    case ALC_INVALID_DEVICE: return GetInvalidDeviceString().c_str();
    case ALC_INVALID_CONTEXT: return GetInvalidContextString().c_str();
    case ALC_OUT_OF_MEMORY: return GetOutOfMemoryString().c_str();

    case ALC_DEVICE_SPECIFIER:
        return GetDefaultName().c_str();

    case ALC_ALL_DEVICES_SPECIFIER:
        if(!Device)
        {
            ProbeAllDevicesList();
            return alcAllDevicesList.c_str();
        }
        {
            auto dev = VerifyDevice(Device);
            if(dev->Type == DeviceType::Capture)
            {
                dev->setError(ALC_INVALID_ENUM);
                return nullptr;
            }
            if(dev->Type == DeviceType::Loopback)
                return GetDefaultName().c_str();

            auto statelock = std::lock_guard{dev->StateLock};
            return dev->mDeviceName.c_str();
        }

    case ALC_CAPTURE_DEVICE_SPECIFIER:
        if(!Device)
        {
            ProbeCaptureDeviceList();
            return alcCaptureDeviceList.c_str();
        }
        {
            auto dev = VerifyDevice(Device);
            if(dev->Type != DeviceType::Capture)
            {
                dev->setError(ALC_INVALID_ENUM);
                return nullptr;
            }

            auto statelock = std::lock_guard{dev->StateLock};
            return dev->mDeviceName.c_str();
        }

    /* Default devices are always first in the list */
    case ALC_DEFAULT_DEVICE_SPECIFIER:
        return GetDefaultName().c_str();

    case ALC_DEFAULT_ALL_DEVICES_SPECIFIER:
        if(alcAllDevicesList.empty())
            ProbeAllDevicesList();

        /* Copy first entry as default. */
        if(!alcAllDevicesArray.empty())
            alcDefaultAllDevicesSpecifier = alcAllDevicesArray.front();
        else
            alcDefaultAllDevicesSpecifier.clear();
        return alcDefaultAllDevicesSpecifier.c_str();

    case ALC_CAPTURE_DEFAULT_DEVICE_SPECIFIER:
        if(alcCaptureDeviceList.empty())
            ProbeCaptureDeviceList();

        /* Copy first entry as default. */
        if(!alcCaptureDeviceArray.empty())
            alcCaptureDefaultDeviceSpecifier = alcCaptureDeviceArray.front();
        else
            alcCaptureDefaultDeviceSpecifier.clear();
        return alcCaptureDefaultDeviceSpecifier.c_str();

    case ALC_EXTENSIONS:
        if(!Device)
            return GetNoDeviceExtString().c_str();
        return GetExtensionString().c_str();

    case ALC_HRTF_SPECIFIER_SOFT:
        {
            auto dev = VerifyDevice(Device);
            auto statelock = std::lock_guard{dev->StateLock};
            return dev->mHrtf ? dev->mHrtfName.c_str() : "";
        }

    default:
        if(!Device)
            al::Device::SetGlobalError(ALC_INVALID_ENUM);
        else
            VerifyDevice(Device)->setError(ALC_INVALID_ENUM);
    }

    return nullptr;
}
catch(al::base_exception&) {
    return nullptr;
}
DefineFuncAlias(alcGetString)

namespace {

/* Helper to get the device latency from the backend, including any fixed
 * latency from post-processing.
 */
auto GetClockLatency(DeviceBase const *const device, BackendBase *const backend) -> ClockLatency
{
    auto ret = backend->getClockLatency();
    ret.Latency += device->FixedLatency;
    return ret;
}

auto GetIntegerv(al::Device *const device, ALCenum const param, std::span<ALCint> const values)
    -> std::size_t
{
    Expects(!values.empty());

    if(!device)
    {
        switch(param)
        {
        case ALC_MAJOR_VERSION:
            values[0] = alcMajorVersion;
            return 1;
        case ALC_MINOR_VERSION:
            values[0] = alcMinorVersion;
            return 1;

        case ALC_EFX_MAJOR_VERSION:
            values[0] = alcEFXMajorVersion;
            return 1;
        case ALC_EFX_MINOR_VERSION:
            values[0] = alcEFXMinorVersion;
            return 1;
        case ALC_MAX_AUXILIARY_SENDS:
            values[0] = MaxSendCount;
            return 1;

        case ALC_ATTRIBUTES_SIZE:
        case ALC_ALL_ATTRIBUTES:
        case ALC_FREQUENCY:
        case ALC_REFRESH:
        case ALC_SYNC:
        case ALC_MONO_SOURCES:
        case ALC_STEREO_SOURCES:
        case ALC_CAPTURE_SAMPLES:
        case ALC_FORMAT_CHANNELS_SOFT:
        case ALC_FORMAT_TYPE_SOFT:
        case ALC_AMBISONIC_LAYOUT_SOFT:
        case ALC_AMBISONIC_SCALING_SOFT:
        case ALC_AMBISONIC_ORDER_SOFT:
        case ALC_MAX_AMBISONIC_ORDER_SOFT:
        case ALC_AUXILIARY_EFFECT_SLOTS_SOFT:
            al::Device::SetGlobalError(ALC_INVALID_DEVICE);
            return 0;

        default:
            al::Device::SetGlobalError(ALC_INVALID_ENUM);
        }
        return 0;
    }

    if(device->Type == DeviceType::Capture)
    {
        static constexpr auto MaxCaptureAttributes = 9;
        switch(param)
        {
        case ALC_ATTRIBUTES_SIZE:
            values[0] = MaxCaptureAttributes;
            return 1;
        case ALC_ALL_ATTRIBUTES:
            if(values.size() >= MaxCaptureAttributes)
            {
                auto i = 0_uz;
                values[i++] = ALC_MAJOR_VERSION;
                values[i++] = alcMajorVersion;
                values[i++] = ALC_MINOR_VERSION;
                values[i++] = alcMinorVersion;
                values[i++] = ALC_CAPTURE_SAMPLES;
                values[i++] = al::saturating_cast<int>(device->Backend->availableSamples());
                values[i++] = ALC_CONNECTED;
                values[i++] = device->Connected.load(std::memory_order_relaxed);
                values[i++] = 0;
                Ensures(i == MaxCaptureAttributes);
                return i;
            }
            device->setError(ALC_INVALID_VALUE);
            return 0;

        case ALC_MAJOR_VERSION:
            values[0] = alcMajorVersion;
            return 1;
        case ALC_MINOR_VERSION:
            values[0] = alcMinorVersion;
            return 1;

        case ALC_CAPTURE_SAMPLES:
            values[0] = al::saturating_cast<ALCint>(device->Backend->availableSamples());
            return 1;

        case ALC_CONNECTED:
            values[0] = device->Connected.load(std::memory_order_acquire);
            return 1;

        default:
            device->setError(ALC_INVALID_ENUM);
        }
        return 0;
    }

    /* render device */
    auto NumAttrsForDevice = [device]
    {
        if(device->Type == DeviceType::Loopback && device->FmtChans == DevFmtChannels::Ambi3D)
            return std::uint8_t{39};
        return std::uint8_t{33};
    };
    switch(param)
    {
    case ALC_ATTRIBUTES_SIZE:
        values[0] = NumAttrsForDevice();
        return 1;

    case ALC_ALL_ATTRIBUTES:
        if(values.size() >= NumAttrsForDevice())
        {
            auto i = 0_uz;
            values[i++] = ALC_MAJOR_VERSION;
            values[i++] = alcMajorVersion;
            values[i++] = ALC_MINOR_VERSION;
            values[i++] = alcMinorVersion;
            values[i++] = ALC_EFX_MAJOR_VERSION;
            values[i++] = alcEFXMajorVersion;
            values[i++] = ALC_EFX_MINOR_VERSION;
            values[i++] = alcEFXMinorVersion;

            values[i++] = ALC_FREQUENCY;
            values[i++] = gsl::narrow_cast<ALCint>(device->mSampleRate);
            if(device->Type != DeviceType::Loopback)
            {
                values[i++] = ALC_REFRESH;
                values[i++] = gsl::narrow_cast<ALCint>(device->mSampleRate / device->mUpdateSize);

                values[i++] = ALC_SYNC;
                values[i++] = ALC_FALSE;
            }
            else
            {
                if(device->FmtChans == DevFmtChannels::Ambi3D)
                {
                    values[i++] = ALC_AMBISONIC_LAYOUT_SOFT;
                    values[i++] = EnumFromDevAmbi(device->mAmbiLayout);

                    values[i++] = ALC_AMBISONIC_SCALING_SOFT;
                    values[i++] = EnumFromDevAmbi(device->mAmbiScale);

                    values[i++] = ALC_AMBISONIC_ORDER_SOFT;
                    values[i++] = gsl::narrow_cast<ALCint>(device->mAmbiOrder);
                }

                values[i++] = ALC_FORMAT_CHANNELS_SOFT;
                values[i++] = EnumFromDevFmt(device->FmtChans);

                values[i++] = ALC_FORMAT_TYPE_SOFT;
                values[i++] = EnumFromDevFmt(device->FmtType);
            }

            values[i++] = ALC_MONO_SOURCES;
            values[i++] = gsl::narrow_cast<ALCint>(device->NumMonoSources);

            values[i++] = ALC_STEREO_SOURCES;
            values[i++] = gsl::narrow_cast<ALCint>(device->NumStereoSources);

            values[i++] = ALC_MAX_AUXILIARY_SENDS;
            values[i++] = gsl::narrow_cast<ALCint>(device->NumAuxSends);

            values[i++] = ALC_HRTF_SOFT;
            values[i++] = device->mHrtf ? ALC_TRUE : ALC_FALSE;

            values[i++] = ALC_HRTF_STATUS_SOFT;
            values[i++] = device->mHrtfStatus;

            values[i++] = ALC_OUTPUT_LIMITER_SOFT;
            values[i++] = device->Limiter ? ALC_TRUE : ALC_FALSE;

            values[i++] = ALC_MAX_AMBISONIC_ORDER_SOFT;
            values[i++] = MaxAmbiOrder;

            values[i++] = ALC_OUTPUT_MODE_SOFT;
            values[i++] = al::to_underlying(device->getOutputMode1());

            values[i++] = ALC_AUXILIARY_EFFECT_SLOTS_SOFT;
            values[i++] = gsl::narrow_cast<ALCint>(device->AuxiliaryEffectSlotMax);

            values[i++] = 0;
            Ensures(i == NumAttrsForDevice());
            return i;
        }
        device->setError(ALC_INVALID_VALUE);
        return 0;

    case ALC_MAJOR_VERSION:
        values[0] = alcMajorVersion;
        return 1;

    case ALC_MINOR_VERSION:
        values[0] = alcMinorVersion;
        return 1;

    case ALC_EFX_MAJOR_VERSION:
        values[0] = alcEFXMajorVersion;
        return 1;

    case ALC_EFX_MINOR_VERSION:
        values[0] = alcEFXMinorVersion;
        return 1;

    case ALC_FREQUENCY:
        values[0] = gsl::narrow_cast<ALCint>(device->mSampleRate);
        return 1;

    case ALC_REFRESH:
        if(device->Type == DeviceType::Loopback)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = gsl::narrow_cast<ALCint>(device->mSampleRate / device->mUpdateSize);
        return 1;

    case ALC_SYNC:
        if(device->Type == DeviceType::Loopback)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = ALC_FALSE;
        return 1;

    case ALC_FORMAT_CHANNELS_SOFT:
        if(device->Type != DeviceType::Loopback)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = EnumFromDevFmt(device->FmtChans);
        return 1;

    case ALC_FORMAT_TYPE_SOFT:
        if(device->Type != DeviceType::Loopback)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = EnumFromDevFmt(device->FmtType);
        return 1;

    case ALC_AMBISONIC_LAYOUT_SOFT:
        if(device->Type != DeviceType::Loopback || device->FmtChans != DevFmtChannels::Ambi3D)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = EnumFromDevAmbi(device->mAmbiLayout);
        return 1;

    case ALC_AMBISONIC_SCALING_SOFT:
        if(device->Type != DeviceType::Loopback || device->FmtChans != DevFmtChannels::Ambi3D)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = EnumFromDevAmbi(device->mAmbiScale);
        return 1;

    case ALC_AMBISONIC_ORDER_SOFT:
        if(device->Type != DeviceType::Loopback || device->FmtChans != DevFmtChannels::Ambi3D)
        {
            device->setError(ALC_INVALID_DEVICE);
            return 0;
        }
        values[0] = gsl::narrow_cast<ALCint>(device->mAmbiOrder);
        return 1;

    case ALC_MONO_SOURCES:
        values[0] = gsl::narrow_cast<ALCint>(device->NumMonoSources);
        return 1;

    case ALC_STEREO_SOURCES:
        values[0] = gsl::narrow_cast<ALCint>(device->NumStereoSources);
        return 1;

    case ALC_MAX_AUXILIARY_SENDS:
        values[0] = gsl::narrow_cast<ALCint>(device->NumAuxSends);
        return 1;

    case ALC_CONNECTED:
        values[0] = device->Connected.load(std::memory_order_acquire);
        return 1;

    case ALC_HRTF_SOFT:
        values[0] = (device->mHrtf ? ALC_TRUE : ALC_FALSE);
        return 1;

    case ALC_HRTF_STATUS_SOFT:
        values[0] = device->mHrtfStatus;
        return 1;

    case ALC_NUM_HRTF_SPECIFIERS_SOFT:
        device->enumerateHrtfs();
        values[0] = al::saturating_cast<ALCint>(device->mHrtfList.size());
        return 1;

    case ALC_OUTPUT_LIMITER_SOFT:
        values[0] = device->Limiter ? ALC_TRUE : ALC_FALSE;
        return 1;

    case ALC_MAX_AMBISONIC_ORDER_SOFT:
        values[0] = MaxAmbiOrder;
        return 1;

    case ALC_OUTPUT_MODE_SOFT:
        values[0] = al::to_underlying(device->getOutputMode1());
        return 1;

    case ALC_AUXILIARY_EFFECT_SLOTS_SOFT:
        values[0] = gsl::narrow_cast<ALCint>(device->AuxiliaryEffectSlotMax);
        return 1;

    default:
        device->setError(ALC_INVALID_ENUM);
    }
    return 0;
}

} // namespace

ALC_API void ALC_APIENTRY alcGetIntegerv(ALCdevice *device, ALCenum param, ALCsizei size,
    ALCint *values) noexcept
try {
    auto const dev = device ? VerifyDevice(device).get() : DeviceRef{};
    if(size <= 0 || values == nullptr)
    {
        if(dev)
            dev->setError(ALC_INVALID_VALUE);
        else
            al::Device::SetGlobalError(ALC_INVALID_VALUE);
    }
    else
    {
        auto const statelock = dev ? std::unique_lock{dev->StateLock}
            : std::unique_lock<std::mutex>{};
        GetIntegerv(std::to_address(dev), param, std::views::counted(values, size));
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcGetIntegerv)

ALC_API void ALC_APIENTRY alcGetInteger64vSOFT(ALCdevice *device, ALCenum pname, ALCsizei size,
    ALCint64SOFT *values) noexcept
try {
    auto const dev = device ? VerifyDevice(device).get() : DeviceRef{};
    if(size <= 0 || values == nullptr)
    {
        if(dev)
            dev->setError(ALC_INVALID_VALUE);
        else
            al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return;
    }

    auto const statelock = dev ? std::unique_lock{dev->StateLock} : std::unique_lock<std::mutex>{};
    const auto valuespan = std::views::counted(values, size);
    if(!dev || dev->Type == DeviceType::Capture)
    {
        auto ivals = std::vector<int>(valuespan.size());
        if(const auto got = GetIntegerv(std::to_address(dev), pname, ivals))
            std::ranges::copy(ivals | std::views::take(got), valuespan.begin());
        return;
    }
    /* render device */
    auto NumAttrsForDevice = [&dev]
    {
        if(dev->Type == DeviceType::Loopback && dev->FmtChans == DevFmtChannels::Ambi3D)
            return std::uint8_t{43};
        return std::uint8_t{37};
    };
    switch(pname)
    {
    case ALC_ATTRIBUTES_SIZE:
        valuespan[0] = ALCint64SOFT{NumAttrsForDevice()};
        break;

    case ALC_ALL_ATTRIBUTES:
        if(valuespan.size() < NumAttrsForDevice())
            dev->setError(ALC_INVALID_VALUE);
        else
        {
            auto i = 0_uz;
            valuespan[i++] = ALC_MAJOR_VERSION;
            valuespan[i++] = alcMajorVersion;
            valuespan[i++] = ALC_MINOR_VERSION;
            valuespan[i++] = alcMinorVersion;
            valuespan[i++] = ALC_EFX_MAJOR_VERSION;
            valuespan[i++] = alcEFXMajorVersion;
            valuespan[i++] = ALC_EFX_MINOR_VERSION;
            valuespan[i++] = alcEFXMinorVersion;

            valuespan[i++] = ALC_FREQUENCY;
            valuespan[i++] = dev->mSampleRate;
            if(dev->Type != DeviceType::Loopback)
            {
                valuespan[i++] = ALC_REFRESH;
                valuespan[i++] = dev->mSampleRate / dev->mUpdateSize;

                valuespan[i++] = ALC_SYNC;
                valuespan[i++] = ALC_FALSE;
            }
            else
            {
                valuespan[i++] = ALC_FORMAT_CHANNELS_SOFT;
                valuespan[i++] = EnumFromDevFmt(dev->FmtChans);

                valuespan[i++] = ALC_FORMAT_TYPE_SOFT;
                valuespan[i++] = EnumFromDevFmt(dev->FmtType);

                if(dev->FmtChans == DevFmtChannels::Ambi3D)
                {
                    valuespan[i++] = ALC_AMBISONIC_LAYOUT_SOFT;
                    valuespan[i++] = EnumFromDevAmbi(dev->mAmbiLayout);

                    valuespan[i++] = ALC_AMBISONIC_SCALING_SOFT;
                    valuespan[i++] = EnumFromDevAmbi(dev->mAmbiScale);

                    valuespan[i++] = ALC_AMBISONIC_ORDER_SOFT;
                    valuespan[i++] = dev->mAmbiOrder;
                }
            }

            valuespan[i++] = ALC_MONO_SOURCES;
            valuespan[i++] = dev->NumMonoSources;

            valuespan[i++] = ALC_STEREO_SOURCES;
            valuespan[i++] = dev->NumStereoSources;

            valuespan[i++] = ALC_MAX_AUXILIARY_SENDS;
            valuespan[i++] = dev->NumAuxSends;

            valuespan[i++] = ALC_HRTF_SOFT;
            valuespan[i++] = (dev->mHrtf ? ALC_TRUE : ALC_FALSE);

            valuespan[i++] = ALC_HRTF_STATUS_SOFT;
            valuespan[i++] = dev->mHrtfStatus;

            valuespan[i++] = ALC_OUTPUT_LIMITER_SOFT;
            valuespan[i++] = dev->Limiter ? ALC_TRUE : ALC_FALSE;

            valuespan[i++] = ALC_MAX_AMBISONIC_ORDER_SOFT;
            valuespan[i++] = MaxAmbiOrder;

            valuespan[i++] = ALC_OUTPUT_MODE_SOFT;
            valuespan[i++] = al::to_underlying(dev->getOutputMode1());

            const auto clock = GetClockLatency(dev.get(), dev->Backend.get());
            valuespan[i++] = ALC_DEVICE_CLOCK_SOFT;
            valuespan[i++] = clock.ClockTime.count();

            valuespan[i++] = ALC_DEVICE_LATENCY_SOFT;
            valuespan[i++] = clock.Latency.count();

            valuespan[i++] = ALC_AUXILIARY_EFFECT_SLOTS_SOFT;
            valuespan[i++] = dev->AuxiliaryEffectSlotMax;

            valuespan[i++] = 0;
            Ensures(i == NumAttrsForDevice());
        }
        break;

    case ALC_DEVICE_CLOCK_SOFT:
    {
        auto samplecount = unsigned{};
        auto refcount = unsigned{};
        auto clocksec = seconds{};
        auto clocknsec = nanoseconds{};
        do {
            refcount = dev->waitForMix();
            samplecount = dev->mSamplesDone.load(std::memory_order_relaxed);
            clocksec = dev->mClockBaseSec.load(std::memory_order_relaxed);
            clocknsec = dev->mClockBaseNSec.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
        } while(refcount != dev->mMixCount.load(std::memory_order_relaxed));

        clocknsec += nanoseconds{seconds{samplecount}} / dev->mSampleRate;
        valuespan[0] = nanoseconds{clocksec + clocknsec}.count();
        break;
    }

    case ALC_DEVICE_LATENCY_SOFT:
        valuespan[0] = GetClockLatency(dev.get(), dev->Backend.get()).Latency.count();
        break;

    case ALC_DEVICE_CLOCK_LATENCY_SOFT:
        if(size < 2)
            dev->setError(ALC_INVALID_VALUE);
        else
        {
            const auto clock = GetClockLatency(dev.get(), dev->Backend.get());
            valuespan[0] = clock.ClockTime.count();
            valuespan[1] = clock.Latency.count();
        }
        break;

    default:
        auto ivals = std::vector<ALCint>(valuespan.size());
        if(const auto got = GetIntegerv(std::to_address(dev), pname, ivals))
            std::ranges::copy(ivals | std::views::take(got), valuespan.begin());
        break;
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcGetInteger64vSOFT)


ALC_API auto ALC_APIENTRY alcIsExtensionPresent(ALCdevice *device, const ALCchar *extName) noexcept
    -> ALCboolean
try {
    auto dev = device ? VerifyDevice(device).get() : DeviceRef{};
    if(!extName)
    {
        if(dev)
            dev->setError(ALC_INVALID_VALUE);
        else
            al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return ALC_FALSE;
    }

    static constexpr auto extarray = GetExtensionArray();
    static constexpr auto nodevextarray = GetNoDeviceExtArray();

    const auto extlist = dev ? std::span{extarray}.subspan(0) : std::span{nodevextarray};
    const auto matchext = [tofind = std::string_view{extName}](const std::string_view entry)
    { return al::ci_equal(tofind, entry); };
    return std::ranges::any_of(extlist, matchext) ? ALC_TRUE : ALC_FALSE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
DefineFuncAlias(alcIsExtensionPresent)


auto ALC_APIENTRY alcGetProcAddress2(ALCdevice *device, const ALCchar *funcName) noexcept
    -> ALCvoid*
{ return alcGetProcAddress(device, funcName); }
DefineFuncAlias(alcGetProcAddress2)

ALC_API auto ALC_APIENTRY alcGetProcAddress(ALCdevice *device, const ALCchar *funcName) noexcept
    -> ALCvoid*
try {
    if(!funcName)
    {
        if(auto dev = device ? VerifyDevice(device).get() : DeviceRef{})
            dev->setError(ALC_INVALID_VALUE);
        else
            al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return nullptr;
    }

#if ALSOFT_EAX
    if(eax_g_is_enabled)
    {
        const auto iter = std::ranges::find(eaxFunctions, std::string_view{funcName},
            &FuncExport::funcName);
        if(iter != eaxFunctions.end())
            return iter->address;
    }
#endif
    const auto iter = std::ranges::find(alcFunctions, std::string_view{funcName},
        &FuncExport::funcName);
    return (iter != std::end(alcFunctions)) ? iter->address : nullptr;
}
catch(al::base_exception&) {
    return nullptr;
}
DefineFuncAlias(alcGetProcAddress)


ALC_API auto ALC_APIENTRY alcGetEnumValue(ALCdevice *device, const ALCchar *enumName) noexcept
    -> ALCenum
try {
    if(!enumName)
    {
        if(auto dev = device ? VerifyDevice(device).get() : DeviceRef{})
            dev->setError(ALC_INVALID_VALUE);
        else
            al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return 0;
    }

#if ALSOFT_EAX
    if(eax_g_is_enabled)
    {
        const auto iter = std::ranges::find(eaxEnumerations, std::string_view{enumName},
            &EnumExport::enumName);
        if(iter != eaxEnumerations.end()) return iter->value;
    }
#endif
    const auto iter = std::ranges::find(alcEnumerations, std::string_view{enumName},
        &EnumExport::enumName);
    return (iter != std::end(alcEnumerations)) ? iter->value : 0;
}
catch(al::base_exception&) {
    return 0;
}
DefineFuncAlias(alcGetEnumValue)


ALC_API auto ALC_APIENTRY alcCreateContext(ALCdevice *device, const ALCint *attrList) noexcept
    -> ALCcontext*
try {
    /* Explicitly hold the list lock while taking the StateLock in case the
     * device is asynchronously destroyed, to ensure this new context is
     * properly cleaned up after being made.
     */
    auto listlock = std::unique_lock{ListLock};
    auto dev = VerifyDevice(device);
    if(dev->Type == DeviceType::Capture || !dev->Connected.load(std::memory_order_relaxed))
    {
        dev->setError(ALC_INVALID_DEVICE);
        return nullptr;
    }
    auto statelock = std::unique_lock{dev->StateLock};
    listlock.unlock();

    dev->mLastError.store(ALC_NO_ERROR);

    const auto attrSpan = SpanFromAttributeList(attrList);
    if(const auto err = UpdateDeviceParams(*dev, attrSpan); err != ALC_NO_ERROR)
    {
        dev->setError(err);
        return nullptr;
    }

    auto ctxflags = ContextFlagBitset{0};
    for(auto const [attrparam, attrvalue] : attrSpan)
    {
        if(attrparam == ALC_CONTEXT_FLAGS_EXT)
        {
            ctxflags = as_unsigned(attrvalue);
            break;
        }
    }

    auto context = al::Context::Create(dev, ctxflags);

    if(auto const volopt = dev->configValue<float>({}, "volume-adjust"))
    {
        if(auto const valf = *volopt; !std::isfinite(valf))
            ERR("volume-adjust must be finite: {:f}", valf);
        else
        {
            const auto db = std::clamp(valf, -24.0f, 24.0f);
            if(db != valf)
                WARN("volume-adjust clamped: {:f}, range: +/-24", valf);
            context->mGainBoost = std::pow(10.0f, db/20.0f);
            TRACE("volume-adjust gain: {:f}", context->mGainBoost);
        }
    }

    {
        using ContextArray = al::FlexArray<ContextBase*>;

        /* Allocate a new context array, which holds 1 more than the current/
         * old array.
         */
        auto *oldarray = dev->mContexts.load();
        auto newarray = ContextArray::Create(oldarray->size() + 1);

        /* Copy the current/old context handles to the new array, appending the
         * new context.
         */
        auto iter = std::ranges::copy(*oldarray, newarray->begin()).out;
        *iter = context.get();

        /* Store the new context array in the device. Wait for any current mix
         * to finish before deleting the old array.
         */
        auto prevarray = dev->mContexts.exchange(std::move(newarray));
        dev->waitForCurrentMix();
    }
    statelock.unlock();

    {
        listlock.lock();
        auto iter = std::ranges::lower_bound(ContextList, context.get(), std::less{},
            [](gsl::not_null<al::Context*> &ctx) { return std::to_address(ctx); });
        ContextList.emplace(iter, context.get());
        listlock.unlock();
    }

    if(auto *slot = context->mDefaultSlot.get())
    {
        try {
            slot->initEffect(0, al::Context::sDefaultEffect.mType,
                al::Context::sDefaultEffect.mProps, *context);
            slot->updateProps(*context);
        }
        catch(std::exception& e) {
            ERR("Exception initializing the default effect: {}", e.what());
        }
    }

    TRACE("Created context {}", voidp{context.get()});
    return context.release();
}
catch(std::bad_alloc&) {
    WARN("Caught bad_alloc exception while creating context");
    VerifyDevice(device)->setError(ALC_OUT_OF_MEMORY);
    return nullptr;
}
catch(al::base_exception&) {
    return nullptr;
}
catch(std::exception &e) {
    ERR("Caught exception in {}: {}", std::source_location::current().function_name(), e.what());
    return nullptr;
}
DefineFuncAlias(alcCreateContext)

ALC_API void ALC_APIENTRY alcDestroyContext(ALCcontext *context) noexcept
{
    if(!gProcessRunning)
        return;

    auto listlock = std::unique_lock{ListLock};
    auto iter = std::ranges::lower_bound(ContextList, context);
    if(iter == ContextList.end() || *iter != context)
    {
        listlock.unlock();
        al::Device::SetGlobalError(ALC_INVALID_CONTEXT);
        return;
    }

    /* Hold a reference to this context so it remains valid until the ListLock
     * is released.
     */
    auto ctx = ContextRef{*iter};
    ContextList.erase(iter);

    auto& device = *ctx->mALDevice;
    auto statelock = std::lock_guard{device.StateLock};

    const auto stopPlayback = device.removeContext(ctx.get()) == 0;
    ctx->deinit();

    if(stopPlayback && device.mDeviceState == DeviceState::Playing)
    {
        device.Backend->stop();
        device.mDeviceState = DeviceState::Configured;
    }
}
DefineFuncAlias(alcDestroyContext)


ALC_API auto ALC_APIENTRY alcGetCurrentContext() noexcept -> ALCcontext*
{
    auto *Context = al::Context::getThreadContext();
    if(!Context) Context = al::Context::sGlobalContext.load();
    return Context;
}
DefineFuncAlias(alcGetCurrentContext)

/** Returns the currently active thread-local context. */
ALC_API auto ALC_APIENTRY alcGetThreadContext() noexcept -> ALCcontext*
{ return al::Context::getThreadContext(); }
DefineFuncAlias(alcGetThreadContext)

ALC_API auto ALC_APIENTRY alcMakeContextCurrent(ALCcontext *context) noexcept -> ALCboolean
try {
    /* context must be valid or nullptr */
    auto ctx = context ? VerifyContext(context).get() : ContextRef{};

    /* Release this reference (if any) to store it in the GlobalContext
     * pointer. Take ownership of the reference (if any) that was previously
     * stored there, and let the reference go.
     */
    while(al::Context::sGlobalContextLock.exchange(true, std::memory_order_acquire)) {
        /* Wait to make sure another thread isn't getting or trying to change
         * the current context as its refcount is decremented.
         */
    }
    ctx = ContextRef{al::Context::sGlobalContext.exchange(ctx.release())};
    al::Context::sGlobalContextLock.store(false, std::memory_order_release);

    /* Take ownership of the thread-local context reference (if any), clearing
     * the storage to null.
     */
    ctx = ContextRef{al::Context::getThreadContext()};
    if(ctx) al::Context::setThreadContext(nullptr);
    /* Reset (decrement) the previous thread-local reference. */

    return ALC_TRUE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
DefineFuncAlias(alcMakeContextCurrent)

/** Makes the given context the active context for the current thread. */
ALC_API auto ALC_APIENTRY alcSetThreadContext(ALCcontext *context) noexcept -> ALCboolean
try {
    /* context must be valid or nullptr */
    auto ctx = context ? VerifyContext(context).get() : ContextRef{};

    /* context's reference count is already incremented */
    auto old = ContextRef{al::Context::getThreadContext()};
    al::Context::setThreadContext(ctx.release());

    return ALC_TRUE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
DefineFuncAlias(alcSetThreadContext)


ALC_API auto ALC_APIENTRY alcGetContextsDevice(ALCcontext *Context) noexcept -> ALCdevice*
try {
    return std::to_address(VerifyContext(Context)->mALDevice);
}
catch(al::base_exception&) {
    return nullptr;
}
DefineFuncAlias(alcGetContextsDevice)


ALC_API auto ALC_APIENTRY alcOpenDevice(const ALCchar *deviceName) noexcept -> ALCdevice*
try {
    InitConfig();

    if(!PlaybackFactory)
    {
        al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return nullptr;
    }

    auto devname = deviceName ? std::string_view{deviceName} : std::string_view{};
    if(!devname.empty())
    {
        TRACE("Opening playback device \"{}\"", devname);
        if(al::ci_equal(devname, GetDefaultName())
#ifdef _WIN32
            /* Some old Windows apps hardcode these expecting OpenAL to use a
             * specific audio API, even when they're not enumerated. Creative's
             * router effectively ignores them too.
             */
            or al::ci_equal(devname, "DirectSound3D"sv)
            or al::ci_equal(devname, "DirectSound"sv)
            or al::ci_equal(devname, "MMSYSTEM"sv)
#endif
            /* Some old Linux apps hardcode configuration strings that were
             * supported by the OpenAL SI. We can't really do anything useful
             * with them, so just ignore.
             */
            or devname.starts_with("'("sv)
            or al::ci_equal(devname, "openal-soft"sv))
            devname = {};
        else
        {
            if constexpr(constexpr auto prefix = GetDevicePrefix(); not prefix.empty())
            {
                if(devname.size() > prefix.size() && devname.starts_with(prefix))
                    devname = devname.substr(prefix.size());
            }
        }
    }
    else
        TRACE("Opening default playback device");

    const auto DefaultSends =
#if ALSOFT_EAX
        eax_g_is_enabled ? unsigned{EAX_MAX_FXSLOTS} :
#endif // ALSOFT_EAX
        unsigned{DefaultSendCount};

    auto device = al::Device::Create(DeviceType::Playback);

    /* Set output format */
    device->FmtChans = DevFmtChannels::Default;
    device->FmtType = DevFmtType::Default;
    device->mSampleRate = DefaultOutputRate;
    device->mUpdateSize = DefaultUpdateSize;
    device->mBufferSize = DefaultUpdateSize * DefaultNumUpdates;

    device->SourcesMax = 256;
    device->NumStereoSources = 1;
    device->NumMonoSources = device->SourcesMax - device->NumStereoSources;
    device->AuxiliaryEffectSlotMax = 64;
    device->NumAuxSends = DefaultSends;

    try {
        auto backend = PlaybackFactory->createBackend(*device, BackendType::Playback);
        auto listlock = std::lock_guard{ListLock};
        backend->open(devname);
        device->mDeviceName = std::string{GetDevicePrefix()}+backend->mDeviceName;
        device->Backend = std::move(backend);
    }
    catch(al::backend_exception &e) {
        WARN("Failed to open playback device: {}", e.what());
        al::Device::SetGlobalError((e.errorCode() == al::backend_error::OutOfMemory)
            ? ALC_OUT_OF_MEMORY : ALC_INVALID_VALUE);
        return nullptr;
    }

    auto checkopt = [&device](const gsl::czstring envname, const std::string_view optname)
    {
        if(auto optval = al::getenv(envname)) return optval;
        return device->configValue<std::string>("game_compat", optname);
    };
    if(auto overrideopt = checkopt("__ALSOFT_VENDOR_OVERRIDE", "vendor-override"sv))
    {
        device->mVendorOverride = std::move(*overrideopt);
        TRACE("Overriding vendor string: \"{}\"", device->mVendorOverride);
    }
    if(auto overrideopt = checkopt("__ALSOFT_VERSION_OVERRIDE", "version-override"sv))
    {
        device->mVersionOverride = std::move(*overrideopt);
        TRACE("Overriding version string: \"{}\"", device->mVersionOverride);
    }
    if(auto overrideopt = checkopt("__ALSOFT_RENDERER_OVERRIDE", "renderer-override"sv))
    {
        device->mRendererOverride = std::move(*overrideopt);
        TRACE("Overriding renderer string: \"{}\"", device->mRendererOverride);
    }

    {
        auto listlock = std::lock_guard{ListLock};
        auto iter = std::ranges::lower_bound(DeviceList, device.get(), std::less{},
            [](gsl::not_null<al::Device*> &dev) { return std::to_address(dev); });
        DeviceList.emplace(iter, device.get());
    }

    TRACE("Created device {}, \"{}\"", voidp{device.get()}, device->mDeviceName);
    return device.release();
}
catch(std::bad_alloc&) {
    WARN("Caught bad_alloc exception while creating playback device");
    al::Device::SetGlobalError(ALC_OUT_OF_MEMORY);
    return nullptr;
}
catch(std::exception &e) {
    ERR("Caught exception in {}: {}", std::source_location::current().function_name(), e.what());
    return nullptr;
}
DefineFuncAlias(alcOpenDevice)

ALC_API auto ALC_APIENTRY alcCloseDevice(ALCdevice *device) noexcept -> ALCboolean
{
    if(!gProcessRunning)
        return ALC_FALSE;

    auto listlock = std::unique_lock{ListLock};
    auto iter = std::ranges::lower_bound(DeviceList, device);
    if(iter == DeviceList.end() || *iter != device)
    {
        al::Device::SetGlobalError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }
    if((*iter)->Type == DeviceType::Capture)
    {
        (*iter)->setError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }

    /* Erase the device, and any remaining contexts left on it, from their
     * respective lists.
     */
    auto dev = DeviceRef{*iter};
    DeviceList.erase(iter);

    auto statelock = std::unique_lock{dev->StateLock};
    if(dev->mDeviceState == DeviceState::Playing)
    {
        dev->Backend->stop();
        dev->mDeviceState = DeviceState::Configured;
    }

    auto prevarray = dev->mContexts.exchange(al::Device::ContextArray::Create(0));
    dev->waitForCurrentMix();

    auto orphanctxs = std::vector<ContextRef>{};
    std::ranges::for_each(*prevarray, [&orphanctxs](ContextBase *ctx)
    {
        const auto ctxiter = std::ranges::lower_bound(ContextList, ctx);
        if(ctxiter != ContextList.end() && *ctxiter == ctx)
        {
            orphanctxs.emplace_back(*ctxiter);
            ContextList.erase(ctxiter);
        }
    });
    listlock.unlock();
    prevarray.reset();

    std::ranges::for_each(orphanctxs, [](al::Context *context)
    {
        WARN("Releasing orphaned context {}", voidp{context});
        context->deinit();
    }, &ContextRef::get);

    return ALC_TRUE;
}
DefineFuncAlias(alcCloseDevice)


/************************************************
 * ALC capture functions
 ************************************************/
ALC_API auto ALC_APIENTRY alcCaptureOpenDevice(const ALCchar *deviceName, ALCuint frequency,
    ALCenum format, ALCsizei samples) noexcept -> ALCdevice*
try {
    InitConfig();

    if(!CaptureFactory)
    {
        al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return nullptr;
    }

    if(samples <= 0)
    {
        al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return nullptr;
    }

    auto devname = deviceName ? std::string_view{deviceName} : std::string_view{};
    if(!devname.empty())
    {
        TRACE("Opening capture device \"{}\"", devname);
        if(al::ci_equal(devname, GetDefaultName()) or al::ci_equal(devname, "openal-soft"sv))
            devname = {};
        else
        {
            if constexpr(constexpr auto prefix = GetDevicePrefix(); not prefix.empty())
            {
                if(devname.size() > prefix.size() && devname.starts_with(prefix))
                    devname = devname.substr(prefix.size());
            }
        }
    }
    else
        TRACE("Opening default capture device");

    auto device = al::Device::Create(DeviceType::Capture);

    auto const decompfmt = DecomposeDevFormat(format);
    if(!decompfmt)
    {
        al::Device::SetGlobalError(ALC_INVALID_ENUM);
        return nullptr;
    }

    device->mSampleRate = frequency;
    device->FmtChans = decompfmt->channels;
    device->FmtType = decompfmt->type;
    device->mFlags.set(DeviceFlag::FrequencyRequest);
    device->mFlags.set(DeviceFlag::ChannelsRequest);
    device->mFlags.set(DeviceFlag::SampleTypeRequest);

    device->mUpdateSize = gsl::narrow_cast<ALCuint>(samples);
    device->mBufferSize = gsl::narrow_cast<ALCuint>(samples);

    TRACE("Capture format: {}, {}, {}hz, {} / {} buffer",
        DevFmtChannelsString(device->FmtChans), DevFmtTypeString(device->FmtType),
        device->mSampleRate, device->mUpdateSize, device->mBufferSize);

    try {
        auto backend = CaptureFactory->createBackend(*device, BackendType::Capture);
        auto listlock = std::lock_guard{ListLock};
        backend->open(devname);
        device->mDeviceName = std::string{GetDevicePrefix()}+backend->mDeviceName;
        device->Backend = std::move(backend);
    }
    catch(al::backend_exception &e) {
        WARN("Failed to open capture device: {}", e.what());
        al::Device::SetGlobalError((e.errorCode() == al::backend_error::OutOfMemory)
            ? ALC_OUT_OF_MEMORY : ALC_INVALID_VALUE);
        return nullptr;
    }

    {
        auto listlock = std::lock_guard{ListLock};
        const auto iter = std::ranges::lower_bound(DeviceList, device.get(), std::less{},
            [](gsl::not_null<al::Device*> &dev) { return std::to_address(dev); });
        DeviceList.emplace(iter, device.get());
    }
    device->mDeviceState = DeviceState::Configured;

    TRACE("Created capture device {}, \"{}\"", voidp{device.get()}, device->mDeviceName);
    return device.release();
}
catch(std::bad_alloc&) {
    WARN("Caught bad_alloc exception while creating capture device");
    al::Device::SetGlobalError(ALC_OUT_OF_MEMORY);
    return nullptr;
}
catch(std::exception &e) {
    ERR("Caught exception in {}: {}", std::source_location::current().function_name(), e.what());
    return nullptr;
}
DefineFuncAlias(alcCaptureOpenDevice)

ALC_API auto ALC_APIENTRY alcCaptureCloseDevice(ALCdevice *device) noexcept -> ALCboolean
{
    if(!gProcessRunning)
        return ALC_FALSE;

    auto listlock = std::unique_lock{ListLock};
    auto iter = std::ranges::lower_bound(DeviceList, device);
    if(iter == DeviceList.end() || *iter != device)
    {
        al::Device::SetGlobalError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }
    if((*iter)->Type != DeviceType::Capture)
    {
        (*iter)->setError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }

    auto dev = DeviceRef{*iter};
    DeviceList.erase(iter);
    listlock.unlock();

    auto statelock = std::lock_guard{dev->StateLock};
    if(dev->mDeviceState == DeviceState::Playing)
    {
        dev->Backend->stop();
        dev->mDeviceState = DeviceState::Configured;
    }

    return ALC_TRUE;
}
DefineFuncAlias(alcCaptureCloseDevice)

ALC_API void ALC_APIENTRY alcCaptureStart(ALCdevice *device) noexcept
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Capture)
    {
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }

    auto statelock = std::lock_guard{dev->StateLock};
    if(!dev->Connected.load(std::memory_order_acquire)
        || dev->mDeviceState < DeviceState::Configured)
        dev->setError(ALC_INVALID_DEVICE);
    else if(dev->mDeviceState != DeviceState::Playing)
    {
        try {
            auto backend = dev->Backend.get();
            backend->start();
            dev->mDeviceState = DeviceState::Playing;
        }
        catch(al::backend_exception& e) {
            ERR("{}", e.what());
            dev->handleDisconnect("{}", e.what());
            dev->setError(ALC_INVALID_DEVICE);
        }
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcCaptureStart)

ALC_API void ALC_APIENTRY alcCaptureStop(ALCdevice *device) noexcept
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Capture)
        dev->setError(ALC_INVALID_DEVICE);
    else
    {
        auto statelock = std::lock_guard{dev->StateLock};
        if(dev->mDeviceState == DeviceState::Playing)
        {
            dev->Backend->stop();
            dev->mDeviceState = DeviceState::Configured;
        }
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcCaptureStop)

ALC_API void ALC_APIENTRY alcCaptureSamples(ALCdevice *device, ALCvoid *buffer, ALCsizei samples)
    noexcept
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Capture)
    {
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }

    if(samples < 0 || (samples > 0 && buffer == nullptr))
    {
        dev->setError(ALC_INVALID_VALUE);
        return;
    }
    if(samples < 1)
        return;

    auto statelock = std::lock_guard{dev->StateLock};
    auto *backend = dev->Backend.get();

    const auto usamples = gsl::narrow<std::size_t>(samples);
    if(usamples > backend->availableSamples())
    {
        dev->setError(ALC_INVALID_VALUE);
        return;
    }

    backend->captureSamples(std::span{static_cast<std::byte*>(buffer),
        usamples*dev->frameSizeFromFmt()});
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcCaptureSamples)


/************************************************
 * ALC loopback functions
 ************************************************/

/** Open a loopback device, for manual rendering. */
ALC_API auto ALC_APIENTRY alcLoopbackOpenDeviceSOFT(const ALCchar *deviceName) noexcept
    -> ALCdevice*
try {
    InitConfig();

    /* Make sure the device name, if specified, is us. */
    if(deviceName && std::string_view{deviceName} != GetDefaultName())
    {
        al::Device::SetGlobalError(ALC_INVALID_VALUE);
        return nullptr;
    }

    const auto DefaultSends =
#if ALSOFT_EAX
        eax_g_is_enabled ? unsigned{EAX_MAX_FXSLOTS} :
#endif // ALSOFT_EAX
        unsigned{DefaultSendCount};

    auto device = al::Device::Create(DeviceType::Loopback);

    device->SourcesMax = 256;
    device->AuxiliaryEffectSlotMax = 64;
    device->NumAuxSends = DefaultSends;

    //Set output format
    device->mBufferSize = 0;
    device->mUpdateSize = 0;

    device->mSampleRate = DefaultOutputRate;
    device->FmtChans = DevFmtChannels::Default;
    device->FmtType = DevFmtType::Default;

    device->NumStereoSources = 1;
    device->NumMonoSources = device->SourcesMax - device->NumStereoSources;

    try {
        auto backend = LoopbackBackendFactory::getFactory().createBackend(*device,
            BackendType::Playback);
        backend->open("Loopback");
        device->mDeviceName = std::string{GetDevicePrefix()}+backend->mDeviceName;
        device->Backend = std::move(backend);
    }
    catch(al::backend_exception &e) {
        WARN("Failed to open loopback device: {}", e.what());
        al::Device::SetGlobalError((e.errorCode() == al::backend_error::OutOfMemory)
            ? ALC_OUT_OF_MEMORY : ALC_INVALID_VALUE);
        return nullptr;
    }

    {
        auto listlock = std::lock_guard{ListLock};
        const auto iter = std::ranges::lower_bound(DeviceList, device.get(), std::less{},
            [](gsl::not_null<al::Device*> &dev) { return std::to_address(dev); });
        DeviceList.emplace(iter, device.get());
    }

    TRACE("Created loopback device {}", voidp{device.get()});
    return device.release();
}
catch(std::bad_alloc&) {
    WARN("Caught bad_alloc exception while creating loopback device");
    al::Device::SetGlobalError(ALC_OUT_OF_MEMORY);
    return nullptr;
}
catch(std::exception &e) {
    ERR("Caught exception in {}: {}", std::source_location::current().function_name(), e.what());
    return nullptr;
}
DefineFuncAlias(alcLoopbackOpenDeviceSOFT)

/**
 * Determines if the loopback device supports the given format for rendering.
 */
ALC_API auto ALC_APIENTRY alcIsRenderFormatSupportedSOFT(ALCdevice *device, ALCsizei freq,
    ALCenum channels, ALCenum type) noexcept -> ALCboolean
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Loopback)
        dev->setError(ALC_INVALID_DEVICE);
    else if(freq <= 0)
        dev->setError(ALC_INVALID_VALUE);
    else
    {
        if(DevFmtTypeFromEnum(type).has_value() && DevFmtChannelsFromEnum(channels).has_value()
            && freq >= int{MinOutputRate} && freq <= int{MaxOutputRate})
            return ALC_TRUE;
    }

    return ALC_FALSE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
DefineFuncAlias(alcIsRenderFormatSupportedSOFT)

/**
 * Renders some samples into a buffer, using the format last set by the
 * attributes given to alcCreateContext.
 */
#if defined(__GNUC__) && defined(__i386__)
/* Needed on x86-32 even without SSE codegen, since the mixer may still use SSE
 * and GCC assumes the stack is aligned (x86-64 ABI guarantees alignment).
 */
[[gnu::force_align_arg_pointer]]
#endif
ALC_API void ALC_APIENTRY alcRenderSamplesSOFT(ALCdevice *device, ALCvoid *buffer,
    ALCsizei samples) noexcept
{
    if(!device) [[unlikely]]
        return al::Device::SetGlobalError(ALC_INVALID_DEVICE);
    /* NOLINTBEGIN(cppcoreguidelines-pro-type-static-cast-downcast)
     * Needs to be real-time safe, so can't do full validation.
     */
    auto const dev = gsl::make_not_null(static_cast<al::Device*>(device));
    /* NOLINTEND(cppcoreguidelines-pro-type-static-cast-downcast) */
    if(dev->Type != DeviceType::Loopback) [[unlikely]]
        return dev->setError(ALC_INVALID_DEVICE);
    if(samples < 0 || (samples > 0 && buffer == nullptr)) [[unlikely]]
        return dev->setError(ALC_INVALID_VALUE);
    dev->renderSamples(buffer, gsl::narrow_cast<ALCuint>(samples), dev->channelsFromFmt());
}
DefineFuncAlias(alcRenderSamplesSOFT)


/************************************************
 * ALC DSP pause/resume functions
 ************************************************/

/** Pause the DSP to stop audio processing. */
ALC_API void ALC_APIENTRY alcDevicePauseSOFT(ALCdevice *device) noexcept
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Playback)
        dev->setError(ALC_INVALID_DEVICE);
    else
    {
        auto statelock = std::lock_guard{dev->StateLock};
        if(dev->mDeviceState == DeviceState::Playing)
        {
            dev->Backend->stop();
            dev->mDeviceState = DeviceState::Configured;
        }
        dev->mFlags.set(DeviceFlag::DevicePaused);
    }
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcDevicePauseSOFT)

/** Resume the DSP to restart audio processing. */
ALC_API void ALC_APIENTRY alcDeviceResumeSOFT(ALCdevice *device) noexcept
try {
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Playback)
    {
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }

    auto statelock = std::lock_guard{dev->StateLock};
    if(!dev->mFlags.test(DeviceFlag::DevicePaused))
        return;
    if(dev->mDeviceState < DeviceState::Configured)
    {
        WARN("Cannot resume unconfigured device");
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }
    if(!dev->Connected.load())
    {
        WARN("Cannot resume a disconnected device");
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }
    dev->mFlags.reset(DeviceFlag::DevicePaused);
    if(dev->mContexts.load()->empty())
        return;

    try {
        auto backend = dev->Backend.get();
        backend->start();
        dev->mDeviceState = DeviceState::Playing;
    }
    catch(al::backend_exception& e) {
        ERR("{}", e.what());
        dev->handleDisconnect("{}", e.what());
        dev->setError(ALC_INVALID_DEVICE);
        return;
    }
    TRACE("Post-resume: {}, {}, {}hz, {} / {} buffer",
        DevFmtChannelsString(dev->FmtChans), DevFmtTypeString(dev->FmtType),
        dev->mSampleRate, dev->mUpdateSize, dev->mBufferSize);
}
catch(al::base_exception&) {
}
DefineFuncAlias(alcDeviceResumeSOFT)


/************************************************
 * ALC HRTF functions
 ************************************************/

/** Gets a string parameter at the given index. */
ALC_API auto ALC_APIENTRY alcGetStringiSOFT(ALCdevice *device, ALCenum paramName, ALCsizei index)
    noexcept -> const ALCchar*
try {
    if(auto const dev = VerifyDevice(device); dev->Type == DeviceType::Capture)
        dev->setError(ALC_INVALID_ENUM);
    else switch(paramName)
    {
    case ALC_HRTF_SPECIFIER_SOFT:
        if(index >= 0 && std::cmp_less(index, dev->mHrtfList.size()))
            return dev->mHrtfList[gsl::narrow_cast<ALCuint>(index)].c_str();
        dev->setError(ALC_INVALID_VALUE);
        break;

    default:
        dev->setError(ALC_INVALID_ENUM);
        break;
    }

    return nullptr;
}
catch(al::base_exception&) {
    return nullptr;
}
DefineFuncAlias(alcGetStringiSOFT)

/** Resets the given device output, using the specified attribute list. */
ALC_API auto ALC_APIENTRY alcResetDeviceSOFT(ALCdevice *device, const ALCint *attribs) noexcept
    -> ALCboolean
try {
    auto listlock = std::unique_lock{ListLock};
    auto dev = VerifyDevice(device);
    if(dev->Type == DeviceType::Capture)
    {
        dev->setError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }
    auto statelock = std::lock_guard{dev->StateLock};
    listlock.unlock();

    /* Force the backend to stop mixing first since we're resetting. Also reset
     * the connected state so lost devices can attempt recover.
     */
    if(dev->mDeviceState == DeviceState::Playing)
    {
        dev->Backend->stop();
        dev->mDeviceState = DeviceState::Configured;
    }

    return ResetDeviceParams(*dev, SpanFromAttributeList(attribs)) ? ALC_TRUE : ALC_FALSE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
DefineFuncAlias(alcResetDeviceSOFT)


/************************************************
 * ALC device reopen functions
 ************************************************/

/** Reopens the given device output, using the specified name and attribute list. */
FORCE_ALIGN auto ALC_APIENTRY alcReopenDeviceSOFT(ALCdevice *device, const ALCchar *deviceName,
    const ALCint *attribs) noexcept -> ALCboolean
try {
    auto listlock = std::unique_lock{ListLock};
    auto dev = VerifyDevice(device);
    if(dev->Type != DeviceType::Playback)
    {
        dev->setError(ALC_INVALID_DEVICE);
        return ALC_FALSE;
    }
    auto statelock = std::lock_guard{dev->StateLock};

    auto devname = std::string_view{deviceName ? deviceName : ""};
    if(!devname.empty())
    {
        if(al::ci_equal(devname, GetDefaultName()))
            devname = {};
        else
        {
            if constexpr(constexpr auto prefix = GetDevicePrefix(); not prefix.empty())
            {
                if(devname.size() > prefix.size() && devname.starts_with(prefix))
                    devname = devname.substr(prefix.size());
            }
        }
    }

    /* Force the backend device to stop first since we're opening another one. */
    const auto wasPlaying = dev->mDeviceState == DeviceState::Playing;
    if(wasPlaying)
    {
        dev->Backend->stop();
        dev->mDeviceState = DeviceState::Configured;
    }

    auto newbackend = BackendPtr{};
    try {
        newbackend = PlaybackFactory->createBackend(*dev, BackendType::Playback);
        newbackend->open(devname);
    }
    catch(al::backend_exception &e) {
        listlock.unlock();
        newbackend = nullptr;

        WARN("Failed to reopen playback device: {}", e.what());
        dev->setError((e.errorCode() == al::backend_error::OutOfMemory)
            ? ALC_OUT_OF_MEMORY : ALC_INVALID_VALUE);

        if(dev->Connected.load(std::memory_order_relaxed) && wasPlaying)
        {
            try {
                auto *backend = dev->Backend.get();
                backend->start();
                dev->mDeviceState = DeviceState::Playing;
            }
            catch(al::backend_exception &be) {
                ERR("{}", be.what());
                dev->handleDisconnect("{}", be.what());
            }
        }
        return ALC_FALSE;
    }
    listlock.unlock();
    dev->mDeviceName = std::string{GetDevicePrefix()}+newbackend->mDeviceName;
    dev->Backend = std::move(newbackend);
    dev->mDeviceState = DeviceState::Unprepared;
    TRACE("Reopened device {}, \"{}\"", voidp{std::to_address(dev)}, dev->mDeviceName);

    std::string{}.swap(dev->mVendorOverride);
    std::string{}.swap(dev->mVersionOverride);
    std::string{}.swap(dev->mRendererOverride);
    auto checkopt = [&dev](const gsl::czstring envname, const std::string_view optname)
    {
        if(auto optval = al::getenv(envname)) return optval;
        return dev->configValue<std::string>("game_compat", optname);
    };
    if(auto overrideopt = checkopt("__ALSOFT_VENDOR_OVERRIDE", "vendor-override"sv))
    {
        dev->mVendorOverride = std::move(*overrideopt);
        TRACE("Overriding vendor string: \"{}\"", dev->mVendorOverride);
    }
    if(auto overrideopt = checkopt("__ALSOFT_VERSION_OVERRIDE", "version-override"sv))
    {
        dev->mVersionOverride = std::move(*overrideopt);
        TRACE("Overriding version string: \"{}\"", dev->mVersionOverride);
    }
    if(auto overrideopt = checkopt("__ALSOFT_RENDERER_OVERRIDE", "renderer-override"sv))
    {
        dev->mRendererOverride = std::move(*overrideopt);
        TRACE("Overriding renderer string: \"{}\"", dev->mRendererOverride);
    }

    /* Always return true even if resetting fails. It shouldn't fail, but this
     * is primarily to avoid confusion by the app seeing the function return
     * false while the device is on the new output anyway. We could try to
     * restore the old backend if this fails, but the configuration would be
     * changed with the new backend and would need to be reset again with the
     * old one, and the provided attributes may not be appropriate or desirable
     * for the old device.
     *
     * In this way, we essentially act as if the function succeeded, but
     * immediately disconnects following it.
     */
    ResetDeviceParams(*dev, SpanFromAttributeList(attribs));
    return ALC_TRUE;
}
catch(std::bad_alloc&) {
    WARN("Caught bad_alloc exception while reopening device");
    al::Device::SetGlobalError(ALC_OUT_OF_MEMORY);
    return ALC_FALSE;
}
catch(al::base_exception&) {
    return ALC_FALSE;
}
catch(std::exception &e) {
    ERR("Caught exception in {}: {}", std::source_location::current().function_name(), e.what());
    return ALC_FALSE;
}
DefineFuncAlias(alcReopenDeviceSOFT)
