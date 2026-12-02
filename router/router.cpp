
#include "config.h"

#include <windows.h>
#include <winnt.h>

#include "version.h"

#if HAVE_CXXMODULES
import common.std;
import openal.alc;

import alsoft.router;
import alstring;
import envutils;
import filesystem;
import format;
import gsl;
import opthelpers;

#else

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "AL/alc.h"

#include "alformat.hpp"
#include "alstring.h"
#include "envutils.hpp"
#include "filesystem.h"
#include "gsl/gsl"
#include "opthelpers.hpp"
#include "router.h"
#endif

namespace {

using namespace std::string_view_literals;

/* C++23 has this... */
struct contains_fn_ {
    template<std::input_iterator I, std::sentinel_for<I> S, typename T,
        typename Proj=std::identity>
        requires std::indirect_binary_predicate<std::ranges::equal_to, std::projected<I, Proj>,
            const T*>
    constexpr auto operator()(I first, S last, const T& value, Proj proj={}) const -> bool
    {
        return std::ranges::find(std::move(first), last, value, proj) != last;
    }

    template<std::ranges::input_range R, typename T, typename Proj=std::identity>
        requires std::indirect_binary_predicate<std::ranges::equal_to,
            std::projected<std::ranges::iterator_t<R>, Proj>, const T*>
    constexpr auto operator()(R&& r, const T& value, Proj proj={}) const -> bool
    {
        const auto last = std::ranges::end(r);
        return std::ranges::find(std::ranges::begin(r), last, value, proj) != last;
    }
};
inline constexpr auto contains =  contains_fn_{};

[[nodiscard]] constexpr
auto get_strview(std::ranges::contiguous_range auto&& str) noexcept
{ return std::basic_string_view{std::ranges::begin(str), std::ranges::find(str, '\0')}; }


auto gAcceptList = std::vector<std::wstring>{};
auto gRejectList = std::vector<std::wstring>{};


void AddModule(HMODULE const module, std::wstring_view const name)
{
    if(contains(DriverList, module, &DriverIface::Module))
    {
        TRACE("Skipping already-loaded module {}", decltype(std::declval<void*>()){module});
        FreeLibrary(module);
        return;
    }
    if(contains(DriverList, name, &DriverIface::Name))
    {
        TRACE("Skipping similarly-named module {}", wstr_to_utf8(name));
        FreeLibrary(module);
        return;
    }

    if(!gAcceptList.empty())
    {
        if(std::ranges::none_of(gAcceptList, [name](std::wstring_view const accept)
            { return al::ci_equal(name, accept); }))
        {
            TRACE("{} not found in ALROUTER_ACCEPT, skipping", wstr_to_utf8(name));
            FreeLibrary(module);
            return;
        }
    }
    if(std::ranges::any_of(gRejectList, [name](std::wstring_view const reject)
        { return al::ci_equal(name, reject); }))
    {
        TRACE("{} found in ALROUTER_REJECT, skipping", wstr_to_utf8(name));
        FreeLibrary(module);
        return;
    }

    auto &newdrv = *DriverList.emplace_back(std::make_unique<DriverIface>(name, module));

    /* Load required functions. */
    auto loadok = true;
    auto do_load = [module,name]<typename T>(T &func, gsl::czstring const fname) -> bool
    {
        if(auto const ptr = GetProcAddress(module, fname))
        {
            /* NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
             * We can't directly cast between function pointer types, so we
             * need to cast to void* first.
             */
            auto const vptr = reinterpret_cast<void*>(ptr);
            func = reinterpret_cast<T>(vptr);
            /* NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast) */
            return true;
        }
        ERR("Failed to find entry point for {} in {}", fname, wstr_to_utf8(name));
        return false;
    };
#define LOAD_PROC(x) loadok &= do_load(newdrv.x, #x)
    LOAD_PROC(alcCreateContext);
    LOAD_PROC(alcMakeContextCurrent);
    LOAD_PROC(alcProcessContext);
    LOAD_PROC(alcSuspendContext);
    LOAD_PROC(alcDestroyContext);
    LOAD_PROC(alcGetCurrentContext);
    LOAD_PROC(alcGetContextsDevice);
    LOAD_PROC(alcOpenDevice);
    LOAD_PROC(alcCloseDevice);
    LOAD_PROC(alcGetError);
    LOAD_PROC(alcIsExtensionPresent);
    LOAD_PROC(alcGetProcAddress);
    LOAD_PROC(alcGetEnumValue);
    LOAD_PROC(alcGetString);
    LOAD_PROC(alcGetIntegerv);
    LOAD_PROC(alcCaptureOpenDevice);
    LOAD_PROC(alcCaptureCloseDevice);
    LOAD_PROC(alcCaptureStart);
    LOAD_PROC(alcCaptureStop);
    LOAD_PROC(alcCaptureSamples);

    LOAD_PROC(alEnable);
    LOAD_PROC(alDisable);
    LOAD_PROC(alIsEnabled);
    LOAD_PROC(alGetString);
    LOAD_PROC(alGetBooleanv);
    LOAD_PROC(alGetIntegerv);
    LOAD_PROC(alGetFloatv);
    LOAD_PROC(alGetDoublev);
    LOAD_PROC(alGetBoolean);
    LOAD_PROC(alGetInteger);
    LOAD_PROC(alGetFloat);
    LOAD_PROC(alGetDouble);
    LOAD_PROC(alGetError);
    LOAD_PROC(alIsExtensionPresent);
    LOAD_PROC(alGetProcAddress);
    LOAD_PROC(alGetEnumValue);
    LOAD_PROC(alListenerf);
    LOAD_PROC(alListener3f);
    LOAD_PROC(alListenerfv);
    LOAD_PROC(alListeneri);
    LOAD_PROC(alListener3i);
    LOAD_PROC(alListeneriv);
    LOAD_PROC(alGetListenerf);
    LOAD_PROC(alGetListener3f);
    LOAD_PROC(alGetListenerfv);
    LOAD_PROC(alGetListeneri);
    LOAD_PROC(alGetListener3i);
    LOAD_PROC(alGetListeneriv);
    LOAD_PROC(alGenSources);
    LOAD_PROC(alDeleteSources);
    LOAD_PROC(alIsSource);
    LOAD_PROC(alSourcef);
    LOAD_PROC(alSource3f);
    LOAD_PROC(alSourcefv);
    LOAD_PROC(alSourcei);
    LOAD_PROC(alSource3i);
    LOAD_PROC(alSourceiv);
    LOAD_PROC(alGetSourcef);
    LOAD_PROC(alGetSource3f);
    LOAD_PROC(alGetSourcefv);
    LOAD_PROC(alGetSourcei);
    LOAD_PROC(alGetSource3i);
    LOAD_PROC(alGetSourceiv);
    LOAD_PROC(alSourcePlayv);
    LOAD_PROC(alSourceStopv);
    LOAD_PROC(alSourceRewindv);
    LOAD_PROC(alSourcePausev);
    LOAD_PROC(alSourcePlay);
    LOAD_PROC(alSourceStop);
    LOAD_PROC(alSourceRewind);
    LOAD_PROC(alSourcePause);
    LOAD_PROC(alSourceQueueBuffers);
    LOAD_PROC(alSourceUnqueueBuffers);
    LOAD_PROC(alGenBuffers);
    LOAD_PROC(alDeleteBuffers);
    LOAD_PROC(alIsBuffer);
    LOAD_PROC(alBufferData);
    LOAD_PROC(alDopplerFactor);
    LOAD_PROC(alDopplerVelocity);
    LOAD_PROC(alSpeedOfSound);
    LOAD_PROC(alDistanceModel);
#undef LOAD_PROC
    if(loadok)
    {
        auto alc_ver = std::array{0, 0};
        newdrv.alcGetIntegerv(nullptr, ALC_MAJOR_VERSION, 1, &alc_ver[0]);
        newdrv.alcGetIntegerv(nullptr, ALC_MINOR_VERSION, 1, &alc_ver[1]);
        if(newdrv.alcGetError(nullptr) == ALC_NO_ERROR)
            newdrv.ALCVer = MakeALCVer(alc_ver[0], alc_ver[1]);
        else
        {
            WARN("Failed to query ALC version for {}, assuming 1.0", wstr_to_utf8(name));
            newdrv.ALCVer = MakeALCVer(1, 0);
        }

        auto do_load2 = [module,name]<typename T>(T &func, gsl::czstring const fname) -> void
        {
            if(auto const ptr = GetProcAddress(module, fname))
            {
                /* NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast) */
                auto const vptr = reinterpret_cast<void*>(ptr);
                func = reinterpret_cast<T>(vptr);
                /* NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast) */
                return;
            }
            WARN("Failed to find optional entry point for {} in {}", fname, wstr_to_utf8(name));
        };
#define LOAD_PROC(x) do_load2(newdrv.x, #x)
        LOAD_PROC(alBufferf);
        LOAD_PROC(alBuffer3f);
        LOAD_PROC(alBufferfv);
        LOAD_PROC(alBufferi);
        LOAD_PROC(alBuffer3i);
        LOAD_PROC(alBufferiv);
        LOAD_PROC(alGetBufferf);
        LOAD_PROC(alGetBuffer3f);
        LOAD_PROC(alGetBufferfv);
        LOAD_PROC(alGetBufferi);
        LOAD_PROC(alGetBuffer3i);
        LOAD_PROC(alGetBufferiv);
#undef LOAD_PROC

        auto do_load3 = [name,&newdrv]<typename T>(T &func, gsl::czstring const fname) -> bool
        {
            if(auto const ptr = newdrv.alcGetProcAddress(nullptr, fname))
            {
                /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
                func = reinterpret_cast<T>(ptr);
                return true;
            }
            ERR("Failed to find entry point for {} in {}", fname, wstr_to_utf8(name));
            return false;
        };
#define LOAD_PROC(x) loadok &= do_load3(newdrv.x, #x)
        if(newdrv.alcIsExtensionPresent(nullptr, "ALC_EXT_thread_local_context"))
        {
            LOAD_PROC(alcSetThreadContext);
            LOAD_PROC(alcGetThreadContext);
        }
        if(newdrv.alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback"))
        {
            LOAD_PROC(alcLoopbackOpenDeviceSOFT);
            LOAD_PROC(alcIsRenderFormatSupportedSOFT);
            LOAD_PROC(alcRenderSamplesSOFT);
        }
#undef LOAD_PROC
    }

    if(!loadok)
    {
        DriverList.pop_back();
        return;
    }
    TRACE("Loaded module {}, {}, ALC {}.{}", decltype(std::declval<void*>()){module},
        wstr_to_utf8(name), newdrv.ALCVer>>8, newdrv.ALCVer&255);
}

void SearchDrivers(std::wstring_view const path)
{
    TRACE("Searching for drivers in {}...", wstr_to_utf8(path));

    auto fdata = WIN32_FIND_DATAW{};
    auto const srchHdl = FindFirstFileW(al::format(L"{}\\*oal.dll", path).c_str(), &fdata);
    if(srchHdl == INVALID_HANDLE_VALUE) return;

    do {
        auto const fnameview = get_strview(fdata.cFileName);

        auto const srchPath = al::format(L"{}\\{}", path, fnameview);
        TRACE("Found {}", wstr_to_utf8(srchPath));

        if(auto const mod = LoadLibraryW(srchPath.c_str()))
            AddModule(mod, fnameview);
        else
            WARN("Could not load {}", wstr_to_utf8(srchPath));
    } while(FindNextFileW(srchHdl, &fdata));
    FindClose(srchHdl);
}

auto GetLoadedModuleDirectory(gsl::cwzstring const name, std::wstring *const moddir) -> bool
{
    auto module = HMODULE{nullptr};

    if(name)
    {
        module = GetModuleHandleW(name);
        if(!module) return false;
    }

    moddir->assign(256, '\0');
    auto res = GetModuleFileNameW(module, moddir->data(), gsl::narrow_cast<DWORD>(moddir->size()));
    if(res >= moddir->size())
    {
        do {
            moddir->append(256, '\0');
            res = GetModuleFileNameW(module, moddir->data(),
                gsl::narrow_cast<DWORD>(moddir->size()));
        } while(res >= moddir->size());
    }
    moddir->resize(res);

    const auto sep0 = moddir->rfind('/');
    const auto sep1 = moddir->rfind('\\');
    if(sep0 < moddir->size() && sep1 < moddir->size())
        moddir->resize(std::max(sep0, sep1));
    else if(sep0 < moddir->size())
        moddir->resize(sep0);
    else if(sep1 < moddir->size())
        moddir->resize(sep1);
    else
        moddir->resize(0);

    return !moddir->empty();
}

} // namespace

void al_print(eLogLevel const level, fmt::string_view const fmt, fmt::format_args&& args)
{
    if(LogLevel < level)
        return;

    auto const prefix = std::invoke([level]
    {
        switch(level)
        {
        case eLogLevel::None: break;
        case eLogLevel::Trace: return "AL Router (II): {}\n"sv;
        case eLogLevel::Warn: return "AL Router (WW): {}\n"sv;
        case eLogLevel::Error: return "AL Router (EE): {}\n"sv;
        }
        return "AL Router (--): {}\n"sv;
    });
    auto &file = LogFile ? LogFile : std::cerr;
    auto const msg = fmt::vformat(fmt, std::move(args));
    fmt::vprint(file, prefix, fmt::make_format_args(msg));
    file.flush();
}

void LoadDriverList()
{
    TRACE("Initializing router v0.1-{} {}", ALSOFT_GIT_COMMIT_HASH, ALSOFT_GIT_BRANCH);

    if(auto const list = al::getenv(L"ALROUTER_ACCEPT"))
    {
        std::ranges::for_each(*list | std::views::split(','), [](auto&& subrange)
        {
            if(!subrange.empty())
                gAcceptList.emplace_back(std::wstring_view{subrange.begin(), subrange.end()});
        });
    }
    if(auto const list = al::getenv(L"ALROUTER_REJECT"))
    {
        std::ranges::for_each(*list | std::views::split(','), [](auto&& subrange)
        {
            if(!subrange.empty())
                gRejectList.emplace_back(std::wstring_view{subrange.begin(), subrange.end()});
        });
    }

    auto dll_path = std::wstring{};
    if(GetLoadedModuleDirectory(L"OpenAL32.dll", &dll_path))
        TRACE("Got DLL path {}", wstr_to_utf8(dll_path));

    auto cwd_path = std::wstring{};
    if(auto const curpath = fs::current_path(); !curpath.empty())
    {
        if constexpr(std::same_as<decltype(curpath)::string_type, std::wstring>)
            cwd_path = curpath.native();
        else
            cwd_path = utf8_to_wstr(al::u8_as_char(curpath.u8string()));
    }
    if(!cwd_path.empty() && (cwd_path.back() == '\\' || cwd_path.back() == '/'))
        cwd_path.pop_back();
    if(!cwd_path.empty())
        TRACE("Got current working directory {}", wstr_to_utf8(cwd_path));

    auto proc_path = std::wstring{};
    if(GetLoadedModuleDirectory(nullptr, &proc_path))
        TRACE("Got proc path {}", wstr_to_utf8(proc_path));

    auto sys_path = std::wstring{};
    if(auto pathlen = GetSystemDirectoryW(nullptr, 0))
    {
        do {
            sys_path.resize(pathlen);
            pathlen = GetSystemDirectoryW(sys_path.data(), pathlen);
        } while(pathlen >= sys_path.size());
        sys_path.resize(pathlen);
    }
    if(!sys_path.empty() && (sys_path.back() == '\\' || sys_path.back() == '/'))
        sys_path.pop_back();
    if(!sys_path.empty())
        TRACE("Got system path {}", wstr_to_utf8(sys_path));

    /* Don't search the DLL's path if it is the same as the current working
     * directory, app's path, or system path (don't want to do duplicate
     * searches, or increase the priority of the app or system path).
     */
    if(!dll_path.empty() && (cwd_path.empty() || dll_path != cwd_path)
        && (proc_path.empty() || dll_path != proc_path)
        && (sys_path.empty() || dll_path != sys_path))
        SearchDrivers(dll_path);
    if(!cwd_path.empty() && (proc_path.empty() || cwd_path != proc_path)
        && (sys_path.empty() || cwd_path != sys_path))
        SearchDrivers(cwd_path);
    if(!proc_path.empty() && (sys_path.empty() || proc_path != sys_path))
        SearchDrivers(proc_path);
    if(!sys_path.empty())
        SearchDrivers(sys_path);

    /* Sort drivers that can enumerate device names to the front. */
    std::ranges::stable_partition(DriverList, [](DriverIface const &drv)
    {
        return drv.ALCVer >= MakeALCVer(1, 1)
            || drv.alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT")
            || drv.alcIsExtensionPresent(nullptr, "ALC_ENUMERATION_EXT");
    }, al::dereference{});

    /* HACK: rapture3d_oal.dll isn't likely to work if it's one distributed for
     * specific games licensed to use it. It will enumerate a Rapture3D device
     * but fail to open. This isn't much of a problem, the device just won't
     * work for users not allowed to use it. But if it's the first in the list
     * where it gets used for the default device, the default device will fail
     * to open. Move it down so it's not used for the default device.
     */
    if(DriverList.size() > 1 and al::ci_equal(DriverList.front()->Name, L"rapture3d_oal.dll"))
        std::swap(*DriverList.begin(), *(DriverList.begin()+1));
}

/* NOLINTNEXTLINE(misc-use-internal-linkage) Needs external linkage for Windows. */
auto APIENTRY DllMain(HINSTANCE, DWORD const reason, void*) -> BOOL
{
    switch(reason)
    {
    case DLL_PROCESS_ATTACH:
        if(auto const logfname = al::getenv(L"ALROUTER_LOGFILE"))
        {
            LogFile.open(fs::path(*logfname));
            if(!LogFile.is_open())
                ERR("Could not open log file: {}", wstr_to_utf8(*logfname));
        }
        if(auto const loglev = al::getenv("ALROUTER_LOGLEVEL"))
        {
            auto endpos = std::size_t{};
            auto const l = std::invoke([&loglev, &endpos] {
                try { return std::stoi(*loglev, &endpos); }
                catch(std::exception& e) {
                    ERR("Exception converting log level value: {}", e.what());
                    return static_cast<int>(LogLevel);
                }
            });
            if(endpos < loglev->size())
                ERR("Invalid log level value: {}", *loglev);
            else if(l < al::to_underlying(eLogLevel::None)
                || l > al::to_underlying(eLogLevel::Trace))
                ERR("Log level out of range: {}", *loglev);
            else
                LogLevel = gsl::narrow_cast<eLogLevel>(l);
        }
        break;

    case DLL_THREAD_ATTACH:
        break;
    case DLL_THREAD_DETACH:
        break;

    case DLL_PROCESS_DETACH:
        DriverList.clear();

        break;
    }
    return TRUE;
}
