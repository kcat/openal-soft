
#include "config.h"

#if HAVE_DYNLOAD

/* HACK: MSVC 19.44.35219.0 seems to have an internal compiler error here,
 * while MSVC 19.52.37029.0 is fine. Avoid using these modules here for the
 * potentially affected versions.
 */
#if defined(_MSC_VER) && _MSC_VER < 1952
#define NO_MODULES 1
#endif

#ifdef _WIN32
#include <windows.h>

#if HAVE_CXXMODULES && !defined(NO_MODULES)
import alstring;
import gsl;

#else

#include "alformat.hpp"
#include "alstring.h"
#include "gsl/gsl"
#endif

#elif defined(HAVE_DLFCN_H)

#include <dlfcn.h>
#endif

#if HAVE_CXXMODULES && !defined(NO_MODULES)
import common.std;
import common.stdext;

#else

#include <string>

#include "dynload.hpp"
#include "expected.hpp"
#include "zstring_view.hpp"
#endif

#ifdef _WIN32
auto LoadLib(al::zstring_view const name) -> al::expected<LibHandle, std::string>
{
    if(auto const res = LoadLibraryW(utf8_to_wstr(name).c_str())) [[likely]]
        return reinterpret_cast<LibHandle>(res); /* NOLINT(cppcoreguidelines-pro-type-reinterpret-cast) */
    auto const err = GetLastError();
    auto message = std::wstring{};
    message.resize(1024u);
    auto const res = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), message.data(),
        gsl::narrow_cast<DWORD>(message.size()), nullptr);
    if(res > 0)
    {
        message.resize(res);
        return al::unexpected(wstr_to_utf8(message));
    }
    return al::unexpected(al::format("LoadLibraryW error: {}", err));
}

void CloseLib(LibHandle const handle)
{
    /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
    FreeLibrary(reinterpret_cast<HMODULE>(handle));
}

auto GetSymbol_(LibHandle const handle, al::zstring_view const name)
    -> al::expected<void*, std::string>
{
    /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
    if(auto const sym = GetProcAddress(reinterpret_cast<HMODULE>(handle), name.c_str())) [[likely]]
    {
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
        return reinterpret_cast<void*>(sym);
    }
    auto const err = GetLastError();
    auto message = std::wstring{};
    message.resize(1024u);
    auto const res = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, err, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), message.data(),
        gsl::narrow_cast<DWORD>(message.size()), nullptr);
    if(res > 0)
    {
        message.resize(res);
        return al::unexpected(wstr_to_utf8(message));
    }
    return al::unexpected(al::format("GetProcAddress error: {}", err));
}

#elif defined(HAVE_DLFCN_H)

auto LoadLib(al::zstring_view const name) -> al::expected<LibHandle, std::string>
{
    if(auto *const handle = dlopen(name.c_str(), RTLD_NOW))
        return static_cast<LibHandle>(handle);

    if(auto *const err = dlerror())
        return al::unexpected(err);
    return al::unexpected("dlerror() == NULL");
}

void CloseLib(LibHandle const handle)
{ dlclose(handle); }

auto GetSymbol_(LibHandle const handle, al::zstring_view const name)
    -> al::expected<void*, std::string>
{
    if(auto *const sym = dlsym(handle, name.c_str()))
        return sym;

    if(auto *const err = dlerror())
        return al::unexpected(err);
    return al::unexpected("dlerror() == NULL");
}
#endif

#endif
