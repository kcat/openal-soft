/**
 * OpenAL cross platform audio library
 * Copyright (C) 1999-2000 by authors.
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

#ifdef _WIN32
#include <windows.h>
#endif

#include <csignal>

#include "direct_defs.h"

#if HAVE_CXXMODULES
import common.std;
import openal;
#include "openal_apientry.h"

import al.iface;
import alc.alconfig;
import alc.context;
import core.except;
import core.logging;
import envutils;
import format;
import gsl;
import numeric;
import zstring_view;
import zudl;

#else

#include <cctype>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"

#include "al/debug.h"
#include "alc/alconfig.hpp"
#include "alc/context.hpp"
#include "alformat.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "envutils.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "zstring_view.hpp"
#include "zudl.hpp"
#endif


namespace {

auto alGetError_(al::Context& context) noexcept -> ALenum
{
    auto const ret = context.mLastThreadError.get();
    if(ret != AL_NO_ERROR) [[unlikely]]
        context.mLastThreadError.set(AL_NO_ERROR);
    return ret;
}

} // namespace


void al::Context::setErrorImpl(ALenum const errorCode, al::string_view const fmt,
    al::format_args args)
{
    const auto message = al::vformat(fmt, std::move(args));

    WARN("Error generated on context {}, code {:#04x}, \"{}\"",
        decltype(std::declval<void*>()){this}, as_unsigned(errorCode), message);
    if(TrapALError)
    {
#ifdef _WIN32
        /* DebugBreak will cause an exception if there is no debugger */
        if(IsDebuggerPresent())
            DebugBreak();
#elif defined(SIGTRAP)
        std::raise(SIGTRAP);
#endif
    }

    if(mLastThreadError.get() == AL_NO_ERROR)
        mLastThreadError.set(errorCode);

    debugMessage(DebugSource::API, DebugType::Error, as_unsigned(errorCode), DebugSeverity::High,
        message);
}

void al::Context::throw_error_impl(ALenum const errorCode, al::string_view const fmt,
    al::format_args args)
{
    setErrorImpl(errorCode, fmt, std::move(args));
    throw al::base_exception{};
}


/* Special-case alGetError since it (potentially) raises a debug signal and
 * returns a non-default value for a null context.
 */
AL_API auto AL_APIENTRY alGetError() noexcept -> ALenum
{
    if(auto const context = GetContextRef()) [[likely]]
        return alGetError_(*context);

    using namespace std::string_view_literals;
    using namespace al::zstring_view_literals;
    static const auto deferror = std::invoke([envname = "__ALSOFT_DEFAULT_ERROR"_zsv,
        optname = "default-error"sv]() -> ALenum
    {
        auto optstr = al::getenv(envname);
        if(!optstr)
            optstr = ConfigValueStr({}, "game_compat", optname);
        if(optstr)
        {
            try {
                auto idx = 0_uz;
                if(auto const value = std::stoi(*optstr, &idx, 0);
                    idx >= optstr->size() || std::isspace(optstr->at(idx)))
                    return value;
            } catch(...) {
            }
            ERR("Invalid default error value: \"{}\"", *optstr);
        }
        return AL_INVALID_OPERATION;
    });

    WARN("Querying error state on null context (implicitly {:#04x})", as_unsigned(deferror));
    if(TrapALError)
    {
#ifdef _WIN32
        if(IsDebuggerPresent())
            DebugBreak();
#elif defined(SIGTRAP)
        raise(SIGTRAP);
#endif
    }
    return deferror;
}
DefineFuncAlias(alGetError)

FORCE_ALIGN auto AL_APIENTRY alGetErrorDirect(ALCcontext *context) noexcept -> ALenum
{
    return alGetError_(*al::verify_context(context));
}
DefineFuncAlias(alGetErrorDirect)
