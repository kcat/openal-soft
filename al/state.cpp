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

#include "alc/inprogext.h"
#include "direct_defs.h"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;
import openal;

import al.iface;
import alc.alu;
import alc.context;
import alc.device;
import alc.version_strings;
import atomic;
import core.except;
import core.logging;
import core.mixer.defs;
import core.voice;
import gsl;
import opthelpers;
#if ALSOFT_EAX
import eax.alapi;
#endif // ALSOFT_EAX

#else

#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include "AL/al.h"
#include "AL/alc.h"
#include "AL/alext.h"

#include "al/debug.h"
#include "al/listener.h"
#include "alc/alu.hpp"
#include "alc/context.hpp"
#include "alc/device.h"
#include "alc/version_strings.hpp"
#include "alformat.hpp"
#include "atomic.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "core/mixer/defs.hpp"
#include "core/voice.h"
#include "envutils.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zstring_view.hpp"
#include "zudl.hpp"
#if ALSOFT_EAX
#include "al/eax/alapi.hpp"
#endif // ALSOFT_EAX
#endif


namespace {

using namespace al::zstring_view_literals;
using ALvoidptr = ALvoid*;

[[nodiscard]] constexpr
auto GetVendorString() noexcept -> al::zstring_view { return "OpenAL Community"_zsv; }
[[nodiscard]] constexpr
auto GetRendererString() noexcept -> al::zstring_view { return "OpenAL Soft"_zsv; }

/* Error Messages */
[[nodiscard]] constexpr
auto GetNoErrorString() noexcept -> al::zstring_view { return "No Error"_zsv; }
[[nodiscard]] constexpr
auto GetInvalidNameString() noexcept -> al::zstring_view { return "Invalid Name"_zsv; }
[[nodiscard]] constexpr
auto GetInvalidEnumString() noexcept -> al::zstring_view { return "Invalid Enum"_zsv; }
[[nodiscard]] constexpr
auto GetInvalidValueString() noexcept -> al::zstring_view { return "Invalid Value"_zsv; }
[[nodiscard]] constexpr
auto GetInvalidOperationString() noexcept -> al::zstring_view { return "Invalid Operation"_zsv; }
[[nodiscard]] constexpr
auto GetOutOfMemoryString() noexcept -> al::zstring_view { return "Out of Memory"_zsv; }
[[nodiscard]] constexpr
auto GetStackOverflowString() noexcept -> al::zstring_view { return "Stack Overflow"_zsv; }
[[nodiscard]] constexpr
auto GetStackUnderflowString() noexcept -> al::zstring_view { return "Stack Underflow"_zsv; }

/* Resampler strings */
template<Resampler rtype> [[nodiscard]] consteval
auto GetResamplerName() noexcept -> al::zstring_view
{
    if constexpr(rtype == Resampler::Point) return "Nearest"_zsv;
    else if constexpr(rtype == Resampler::Linear) return "Linear"_zsv;
    else if constexpr(rtype == Resampler::Spline) return "Cubic Spline"_zsv;
    else if constexpr(rtype == Resampler::Gaussian) return "4-point Gaussian"_zsv;
    else if constexpr(rtype == Resampler::FastBSinc12) return "11th order Sinc (fast)"_zsv;
    else if constexpr(rtype == Resampler::BSinc12) return "11th order Sinc"_zsv;
    else if constexpr(rtype == Resampler::FastBSinc24) return "23rd order Sinc (fast)"_zsv;
    else if constexpr(rtype == Resampler::BSinc24) return "23rd order Sinc"_zsv;
    else if constexpr(rtype == Resampler::FastBSinc48) return "47th order Sinc (fast)"_zsv;
    else if constexpr(rtype == Resampler::BSinc48) return "47th order Sinc"_zsv;
    else
    {
        static_assert(al::dependent_false_v<rtype>, "Invalid resampler type");
        return {};
    }
}

[[nodiscard]] constexpr
auto GetResamplerName(Resampler const rtype) -> al::zstring_view
{
#define HANDLE_RESAMPLER(r) case r: return GetResamplerName<r>()
    switch(rtype)
    {
    HANDLE_RESAMPLER(Resampler::Point);
    HANDLE_RESAMPLER(Resampler::Linear);
    HANDLE_RESAMPLER(Resampler::Spline);
    HANDLE_RESAMPLER(Resampler::Gaussian);
    HANDLE_RESAMPLER(Resampler::FastBSinc12);
    HANDLE_RESAMPLER(Resampler::BSinc12);
    HANDLE_RESAMPLER(Resampler::FastBSinc24);
    HANDLE_RESAMPLER(Resampler::BSinc24);
    HANDLE_RESAMPLER(Resampler::FastBSinc48);
    HANDLE_RESAMPLER(Resampler::BSinc48);
    }
#undef HANDLE_RESAMPLER
    /* Should never get here. */
    throw std::runtime_error{"Unexpected resampler index"};
}

constexpr auto DistanceModelFromALenum(ALenum model) noexcept -> std::optional<DistanceModel>
{
    switch(model)
    {
    case AL_NONE: return DistanceModel::Disable;
    case AL_INVERSE_DISTANCE: return DistanceModel::Inverse;
    case AL_INVERSE_DISTANCE_CLAMPED: return DistanceModel::InverseClamped;
    case AL_LINEAR_DISTANCE: return DistanceModel::Linear;
    case AL_LINEAR_DISTANCE_CLAMPED: return DistanceModel::LinearClamped;
    case AL_EXPONENT_DISTANCE: return DistanceModel::Exponent;
    case AL_EXPONENT_DISTANCE_CLAMPED: return DistanceModel::ExponentClamped;
    }
    return std::nullopt;
}
constexpr auto ALenumFromDistanceModel(DistanceModel model) -> ALenum
{
    switch(model)
    {
    case DistanceModel::Disable: return AL_NONE;
    case DistanceModel::Inverse: return AL_INVERSE_DISTANCE;
    case DistanceModel::InverseClamped: return AL_INVERSE_DISTANCE_CLAMPED;
    case DistanceModel::Linear: return AL_LINEAR_DISTANCE;
    case DistanceModel::LinearClamped: return AL_LINEAR_DISTANCE_CLAMPED;
    case DistanceModel::Exponent: return AL_EXPONENT_DISTANCE;
    case DistanceModel::ExponentClamped: return AL_EXPONENT_DISTANCE_CLAMPED;
    }
    throw std::runtime_error{al::format("Unexpected distance model {:#x}",
        al::to_underlying(model))};
}

enum class PropertyValue : ALenum {
    DopplerFactor = AL_DOPPLER_FACTOR,
    DopplerVelocity = AL_DOPPLER_VELOCITY,
    DistanceModel = AL_DISTANCE_MODEL,
    SpeedOfSound = AL_SPEED_OF_SOUND,
    DeferredUpdates = AL_DEFERRED_UPDATES_SOFT,
    GainLimit = AL_GAIN_LIMIT_SOFT,
    NumResamplers = AL_NUM_RESAMPLERS_SOFT,
    DefaultResampler = AL_DEFAULT_RESAMPLER_SOFT,
    DebugLoggedMessages = AL_DEBUG_LOGGED_MESSAGES_EXT,
    DebugNextLoggedMessageLength = AL_DEBUG_NEXT_LOGGED_MESSAGE_LENGTH_EXT,
    MaxDebugMessageLength = AL_MAX_DEBUG_MESSAGE_LENGTH_EXT,
    MaxDebugLoggedMessages = AL_MAX_DEBUG_LOGGED_MESSAGES_EXT,
    MaxDebugGroupStackDepth = AL_MAX_DEBUG_GROUP_STACK_DEPTH_EXT,
    MaxLabelLength = AL_MAX_LABEL_LENGTH_EXT,
    ContextFlags = AL_CONTEXT_FLAGS_EXT,
#if ALSOFT_EAX
    EaxRamSize = AL_EAX_RAM_SIZE,
    EaxRamFree = AL_EAX_RAM_FREE,
#endif
};

enum class PropertyPtrValue : ALenum {
    EventCallbackFunction = AL_EVENT_CALLBACK_FUNCTION_SOFT,
    EventCallbackUserParam = AL_EVENT_CALLBACK_USER_PARAM_SOFT,

    DebugCallbackFunction = AL_DEBUG_CALLBACK_FUNCTION_EXT,
    DebugCallbackUserParam = AL_DEBUG_CALLBACK_USER_PARAM_EXT,
};

template<typename T>
struct PropertyCastType {
    template<typename U> [[nodiscard]]
    constexpr auto operator()(U&& value) const noexcept -> T
    { return gsl::narrow_cast<T>(std::forward<U>(value)); }
};
/* Special-case ALboolean to be an actual bool instead of a char type. */
template<>
struct PropertyCastType<ALboolean> {
    template<typename U> [[nodiscard]]
    constexpr auto operator()(U&& value) const noexcept -> ALboolean
    { return gsl::narrow_cast<bool>(std::forward<U>(value)) ? AL_TRUE : AL_FALSE; }
};


template<typename T>
auto GetSizeChecker(al::Context& context, ALenum const prop, std::span<T> const values)
{
    return [=,&context](std::size_t const expect) -> void
    {
        if(values.size() >= expect) [[likely]] return;
        context.throw_error(AL_INVALID_ENUM, "Property {:#04x} expects {} value{}, got {}",
            as_unsigned(prop), expect, (expect==1) ? "" : "s", values.size());
    };
}


template<typename T>
auto GetValue(al::Context& context, ALenum const pname, std::span<T> const values) -> void
{
    static constexpr auto cast_value = PropertyCastType<T>{};
    auto CheckSize = GetSizeChecker(context, pname, values);

    switch(PropertyValue{pname})
    {
    case PropertyValue::DopplerFactor:
        CheckSize(1);
        values[0] = cast_value(context.mDopplerFactor);
        return;

    case PropertyValue::DopplerVelocity:
        if(context.mContextFlags.test(ContextFlags::DebugBit)) [[unlikely]]
            context.debugMessage(DebugSource::API, DebugType::DeprecatedBehavior, 0,
                DebugSeverity::Medium,
                "AL_DOPPLER_VELOCITY is deprecated in AL 1.1, use AL_SPEED_OF_SOUND; "
                "AL_DOPPLER_VELOCITY -> AL_SPEED_OF_SOUND / 343.3f");
        CheckSize(1);
        values[0] = cast_value(context.mDopplerVelocity);
        return;

    case PropertyValue::SpeedOfSound:
        CheckSize(1);
        values[0] = cast_value(context.mSpeedOfSound);
        return;

    case PropertyValue::GainLimit:
        CheckSize(1);
        values[0] = cast_value(GainMixMax / context.mGainBoost);
        return;

    case PropertyValue::DeferredUpdates:
        CheckSize(1);
        values[0] = cast_value(context.mDeferUpdates ? AL_TRUE : AL_FALSE);
        return;

    case PropertyValue::DistanceModel:
        CheckSize(1);
        values[0] = cast_value(ALenumFromDistanceModel(context.mDistanceModel));
        return;

    case PropertyValue::NumResamplers:
        CheckSize(1);
        values[0] = cast_value(al::to_underlying(Resampler::Max) + 1);
        return;

    case PropertyValue::DefaultResampler:
        CheckSize(1);
        values[0] = cast_value(al::to_underlying(ResamplerDefault));
        return;

    case PropertyValue::DebugLoggedMessages:
    {
        CheckSize(1);
        auto debuglock = std::lock_guard{context.mDebugCbLock};
        values[0] = cast_value(context.mDebugLog.size());
        return;
    }

    case PropertyValue::DebugNextLoggedMessageLength:
    {
        CheckSize(1);
        auto debuglock = std::lock_guard{context.mDebugCbLock};
        values[0] = cast_value(context.mDebugLog.empty() ? 0_uz
            : (context.mDebugLog.front().mMessage.size()+1));
        return;
    }

    case PropertyValue::MaxDebugMessageLength:
        CheckSize(1);
        values[0] = cast_value(MaxDebugMessageLength);
        return;

    case PropertyValue::MaxDebugLoggedMessages:
        CheckSize(1);
        values[0] = cast_value(MaxDebugLoggedMessages);
        return;

    case PropertyValue::MaxDebugGroupStackDepth:
        CheckSize(1);
        values[0] = cast_value(MaxDebugGroupDepth);
        return;

    case PropertyValue::MaxLabelLength:
        CheckSize(1);
        values[0] = cast_value(MaxObjectLabelLength);
        return;

    case PropertyValue::ContextFlags:
        CheckSize(1);
        values[0] = cast_value(context.mContextFlags.to_ulong());
        return;

#if ALSOFT_EAX
#define EAX_ERROR "[alGetInteger] EAX not enabled"

    case PropertyValue::EaxRamSize:
        if(eax_g_is_enabled)
        {
            CheckSize(1);
            values[0] = cast_value(eax_x_ram_max_size);
            return;
        }
        [[fallthrough]];
    case PropertyValue::EaxRamFree:
        if(eax_g_is_enabled)
        {
            CheckSize(1);
            auto &device = *context.mALDevice;
            auto devlock = std::lock_guard{device.BufferLock};
            values[0] = cast_value(device.eax_x_ram_free_size);
            return;
        }
        ERR(EAX_ERROR);
        break;

#undef EAX_ERROR
#endif // ALSOFT_EAX
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid context property {:#04x}", as_unsigned(pname));
}

template<>
auto GetValue(al::Context &context, ALenum const pname, std::span<ALvoid*> const values) -> void
{
    auto CheckSize = GetSizeChecker(context, pname, values);

    switch(PropertyPtrValue{pname})
    {
    case PropertyPtrValue::EventCallbackFunction:
        CheckSize(1);
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
        values[0] = reinterpret_cast<void*>(context.mEventCb);
        return;
    case PropertyPtrValue::EventCallbackUserParam:
        CheckSize(1);
        values[0] = context.mEventParam;
        return;

    case PropertyPtrValue::DebugCallbackFunction:
        CheckSize(1);
        /* NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast) */
        values[0] = reinterpret_cast<void*>(context.mDebugCb);
        return;
    case PropertyPtrValue::DebugCallbackUserParam:
        CheckSize(1);
        values[0] = context.mDebugParam;
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid context pointer property {:#04x}",
        as_unsigned(pname));
}


[[nodiscard]] constexpr
auto NumValsByProp(ALenum const pname) noexcept -> unsigned
{
    switch(PropertyValue{pname})
    {
    case PropertyValue::DopplerFactor:
    case PropertyValue::DopplerVelocity:
    case PropertyValue::SpeedOfSound:
    case PropertyValue::GainLimit:
    case PropertyValue::DeferredUpdates:
    case PropertyValue::DistanceModel:
    case PropertyValue::NumResamplers:
    case PropertyValue::DefaultResampler:
    case PropertyValue::DebugLoggedMessages:
    case PropertyValue::DebugNextLoggedMessageLength:
    case PropertyValue::MaxDebugMessageLength:
    case PropertyValue::MaxDebugLoggedMessages:
    case PropertyValue::MaxDebugGroupStackDepth:
    case PropertyValue::MaxLabelLength:
    case PropertyValue::ContextFlags:
        return 1;
#if ALSOFT_EAX
    case PropertyValue::EaxRamSize:
    case PropertyValue::EaxRamFree:
        if(eax_g_is_enabled)
            return 1;
        return 0;
#endif // ALSOFT_EAX
    }
    switch(PropertyPtrValue{pname})
    {
    case PropertyPtrValue::EventCallbackFunction:
    case PropertyPtrValue::EventCallbackUserParam:
    case PropertyPtrValue::DebugCallbackFunction:
    case PropertyPtrValue::DebugCallbackUserParam:
        return 1;
    }
    return 0;
}

template<typename T>
auto GetValue(al::Context& context, ALenum const pname, T*const values) -> void
{
    if(!values) [[unlikely]]
        context.throw_error(AL_INVALID_ENUM, "NULL pointer");
    GetValue(context, pname, std::span{values, NumValsByProp(pname)});
}


void UpdateProps(al::Context &context)
{
    if(!context.mDeferUpdates)
        UpdateContextProps(context);
    else
        context.mPropsDirty = true;
}

void alEnable_(al::Context& context, ALenum const capability) noexcept
{
    switch(capability)
    {
    case AL_SOURCE_DISTANCE_MODEL:
        {
            auto proplock = std::lock_guard{context.mPropLock};
            context.mSourceDistanceModel = true;
            UpdateProps(context);
        }
        return;

    case AL_DEBUG_OUTPUT_EXT:
        context.mDebugEnabled.store(true);
        return;

    case AL_STOP_SOURCES_ON_DISCONNECT_SOFT:
        context.setError(AL_INVALID_OPERATION, "Re-enabling AL_STOP_SOURCES_ON_DISCONNECT_SOFT not yet supported");
        return;
    }
    context.setError(AL_INVALID_VALUE, "Invalid enable property {:#04x}",
        as_unsigned(capability));
}

void alDisable_(al::Context& context, ALenum const capability) noexcept
{
    switch(capability)
    {
    case AL_SOURCE_DISTANCE_MODEL:
        {
            auto proplock = std::lock_guard{context.mPropLock};
            context.mSourceDistanceModel = false;
            UpdateProps(context);
        }
        return;

    case AL_DEBUG_OUTPUT_EXT:
        context.mDebugEnabled.store(false);
        return;

    case AL_STOP_SOURCES_ON_DISCONNECT_SOFT:
        context.mStopVoicesOnDisconnect.store(false);
        return;
    }
    context.setError(AL_INVALID_VALUE, "Invalid disable property {:#04x}",
        as_unsigned(capability));
}

auto alIsEnabled_(al::Context& context, ALenum capability) noexcept -> ALboolean
{
    auto proplock = std::lock_guard{context.mPropLock};
    switch(capability)
    {
    case AL_SOURCE_DISTANCE_MODEL: return context.mSourceDistanceModel ? AL_TRUE : AL_FALSE;
    case AL_DEBUG_OUTPUT_EXT: return context.mDebugEnabled ? AL_TRUE : AL_FALSE;
    case AL_STOP_SOURCES_ON_DISCONNECT_SOFT:
        return context.mStopVoicesOnDisconnect.load() ? AL_TRUE : AL_FALSE;
    }
    context.setError(AL_INVALID_VALUE, "Invalid is enabled property {:#04x}",
        as_unsigned(capability));
    return AL_FALSE;
}


auto alGetString_(al::Context& context, ALenum pname) noexcept -> gsl::czstring
{
    switch(pname)
    {
    case AL_VENDOR:
        if(auto const &device = *context.mALDevice; !device.mVendorOverride.empty())
            return device.mVendorOverride.c_str();
        return GetVendorString().c_str();
    case AL_VERSION:
        if(auto const &device = *context.mALDevice; !device.mVersionOverride.empty())
            return device.mVersionOverride.c_str();
        return GetLibraryVersionString().c_str();
    case AL_RENDERER:
        if(auto const &device = *context.mALDevice; !device.mRendererOverride.empty())
            return device.mRendererOverride.c_str();
        return GetRendererString().c_str();
    case AL_EXTENSIONS: return context.mExtensionsString.c_str();
    case AL_NO_ERROR: return GetNoErrorString().c_str();
    case AL_INVALID_NAME: return GetInvalidNameString().c_str();
    case AL_INVALID_ENUM: return GetInvalidEnumString().c_str();
    case AL_INVALID_VALUE: return GetInvalidValueString().c_str();
    case AL_INVALID_OPERATION: return GetInvalidOperationString().c_str();
    case AL_OUT_OF_MEMORY: return GetOutOfMemoryString().c_str();
    case AL_STACK_OVERFLOW_EXT: return GetStackOverflowString().c_str();
    case AL_STACK_UNDERFLOW_EXT: return GetStackUnderflowString().c_str();
    }
    context.setError(AL_INVALID_VALUE, "Invalid string property {:#04x}", as_unsigned(pname));
    return nullptr;
}


void alDopplerFactor_(al::Context& context, ALfloat value) noexcept
{
    if(!(value >= 0.0f && std::isfinite(value)))
        context.setError(AL_INVALID_VALUE, "Doppler factor {} out of range", value);
    else
    {
        auto proplock = std::lock_guard{context.mPropLock};
        context.mDopplerFactor = value;
        UpdateProps(context);
    }
}

void alSpeedOfSound_(al::Context& context, ALfloat value) noexcept
{
    if(!(value > 0.0f && std::isfinite(value)))
        context.setError(AL_INVALID_VALUE, "Speed of sound {} out of range", value);
    else
    {
        auto proplock = std::lock_guard{context.mPropLock};
        context.mSpeedOfSound = value;
        UpdateProps(context);
    }
}

void alDistanceModel_(al::Context& context, ALenum value) noexcept
{
    if(auto model = DistanceModelFromALenum(value))
    {
        auto proplock = std::lock_guard{context.mPropLock};
        context.mDistanceModel = *model;
        if(!context.mSourceDistanceModel)
            UpdateProps(context);
    }
    else
        context.setError(AL_INVALID_VALUE, "Distance model {:#04x} out of range",
            as_unsigned(value));
}


auto alGetStringiSOFT_(al::Context& context, ALenum pname, ALsizei index) noexcept -> gsl::czstring
{
    switch(pname)
    {
    case AL_RESAMPLER_NAME_SOFT:
        if(index >= 0 && index <= al::to_underlying(Resampler::Max))
            return GetResamplerName(gsl::narrow_cast<Resampler>(index)).c_str();
        context.setError(AL_INVALID_VALUE, "Resampler name index {} out of range", index);
        return nullptr;
    }
    context.setError(AL_INVALID_VALUE, "Invalid string indexed property {:#04x}",
        as_unsigned(pname));
    return nullptr;
}


void alDeferUpdatesSOFT_(al::Context& context) noexcept
{
    auto proplock = std::lock_guard{context.mPropLock};
    context.deferUpdates();
}

void alProcessUpdatesSOFT_(al::Context& context) noexcept
{
    auto proplock = std::lock_guard{context.mPropLock};
    context.processUpdates();
}

} // namespace

/* WARNING: Non-standard export! Not part of any extension, or exposed in the
 * alcFunctions list.
 */
AL_API auto AL_APIENTRY alsoft_get_version() noexcept -> const ALchar*
{
    static const auto spoof = al::getenv("ALSOFT_SPOOF_VERSION");
    if(spoof) return spoof->c_str();
    return GetBuildVersionString().c_str();
}


DECL_FUNC(AL_API, void, alEnable, ALenum,capability)
DECL_FUNC(AL_API, void, alDisable, ALenum,capability)
DECL_FUNC(AL_API, ALboolean, alIsEnabled, ALenum,capability)

#define DECL_GETFUNC(DECL, R, Name, Ext)                                      \
DECL auto AL_APIENTRY Name##Ext(ALenum const pname) noexcept -> R             \
try {                                                                         \
    auto value = R{};                                                         \
    if(auto context = GetContextRef()) [[likely]]                             \
        GetValue(*context, pname, std::span{&value, 1});                      \
    return value;                                                             \
}                                                                             \
catch(al::base_exception&) {                                                  \
    return R{};                                                               \
}                                                                             \
catch(std::exception &e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
    return R{};                                                               \
}                                                                             \
DefineFuncAlias(Name##Ext)                                                    \
FORCE_ALIGN auto AL_APIENTRY Name##Direct##Ext(ALCcontext*const context,      \
    ALenum const pname) noexcept -> R                                         \
try {                                                                         \
    auto value = R{};                                                         \
    GetValue(*al::verify_context(context), pname, std::span{&value, 1});      \
    return value;                                                             \
}                                                                             \
catch(al::base_exception&) {                                                  \
    return R{};                                                               \
}                                                                             \
catch(std::exception &e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
    return R{};                                                               \
}                                                                             \
DefineFuncAlias(Name##Direct##Ext)                                            \
DECL auto AL_APIENTRY Name##v##Ext(ALenum const pname, R*const values)        \
    noexcept -> void                                                          \
try {                                                                         \
    if(auto context = GetContextRef()) [[likely]]                             \
        GetValue(*context, pname, values);                                    \
}                                                                             \
catch(al::base_exception&) {                                                  \
}                                                                             \
catch(std::exception &e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
}                                                                             \
DefineFuncAlias(Name##v##Ext)                                                 \
FORCE_ALIGN auto AL_APIENTRY Name##vDirect##Ext(ALCcontext*const context,     \
    ALenum const pname, R*const values) noexcept -> void                      \
try {                                                                         \
    GetValue(*al::verify_context(context), pname, values);                    \
}                                                                             \
catch(al::base_exception&) {                                                  \
}                                                                             \
catch(std::exception &e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
}                                                                             \
DefineFuncAlias(Name##vDirect##Ext)

DECL_GETFUNC(AL_API, ALboolean, alGetBoolean,)
DECL_GETFUNC(AL_API, ALdouble, alGetDouble,)
DECL_GETFUNC(AL_API, ALfloat, alGetFloat,)
DECL_GETFUNC(AL_API, ALint, alGetInteger,)

DECL_GETFUNC(FORCE_ALIGN, ALvoidptr, alGetPointer,EXT)
DECL_GETFUNC(AL_API, ALint64SOFT, alGetInteger64,SOFT)
DECL_GETFUNC(AL_API, ALvoidptr, alGetPointer,SOFT)
#undef DECL_GETFUNC

#define DECL_GETFUNC(R, Name)                                                 \
FORCE_ALIGN auto AL_APIENTRY Name##vzSOFT(ALenum const pname, R*const values, \
    std::size_t const count) noexcept -> void                                 \
try {                                                                         \
    if(auto context = GetContextRef()) [[likely]]                             \
        GetValue(*context, pname, std::span{values, count});                  \
}                                                                             \
catch(al::base_exception&) {                                                  \
}                                                                             \
catch(std::exception& e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
}                                                                             \
DefineFuncAlias(Name##vzSOFT)                                                 \
FORCE_ALIGN auto AL_APIENTRY Name##vzDirectSOFT(ALCcontext*const context,     \
    ALenum const pname, R*const values, std::size_t const count) noexcept     \
    -> void                                                                   \
try {                                                                         \
    GetValue(*al::verify_context(context), pname, std::span{values, count});  \
}                                                                             \
catch(al::base_exception&) {                                                  \
}                                                                             \
catch(std::exception& e) {                                                    \
    ERR("Caught exception: {}", e.what());                                    \
}                                                                             \
DefineFuncAlias(Name##vzDirectSOFT)

DECL_GETFUNC(ALboolean, alGetBoolean)
DECL_GETFUNC(ALdouble, alGetDouble)
DECL_GETFUNC(ALfloat, alGetFloat)
DECL_GETFUNC(ALint, alGetInteger)

DECL_GETFUNC(ALvoidptr, alGetPointer)
DECL_GETFUNC(ALint64SOFT, alGetInteger64)
#undef DECL_GETFUNC


DECL_FUNC(AL_API, const ALchar*, alGetString, ALenum,pname)

DECL_FUNC(AL_API, void, alDopplerFactor, ALfloat,value)
DECL_FUNC(AL_API, void, alSpeedOfSound, ALfloat,value)
DECL_FUNC(AL_API, void, alDistanceModel, ALenum,value)

DECL_FUNCEXT(AL_API, void, alDeferUpdates,SOFT)
DECL_FUNCEXT(AL_API, void, alProcessUpdates,SOFT)

DECL_FUNCEXT(AL_API, const ALchar*, alGetStringi,SOFT, ALenum,pname, ALsizei,index)


AL_API void AL_APIENTRY alDopplerVelocity(ALfloat value) noexcept
{
    auto context = GetContextRef();
    if(!context) [[unlikely]] return;

    if(context->mContextFlags.test(ContextFlags::DebugBit)) [[unlikely]]
        context->debugMessage(DebugSource::API, DebugType::DeprecatedBehavior, 1,
            DebugSeverity::Medium,
            "alDopplerVelocity is deprecated in AL 1.1, use alSpeedOfSound; "
            "alDopplerVelocity(x) -> alSpeedOfSound(343.3f * x)");

    if(!(value >= 0.0f && std::isfinite(value)))
        context->setError(AL_INVALID_VALUE, "Doppler velocity {} out of range", value);
    else
    {
        auto proplock = std::lock_guard{context->mPropLock};
        context->mDopplerVelocity = value;
        UpdateProps(*context);
    }
}
DefineFuncAlias(alDopplerVelocity)


void UpdateContextProps(al::Context &context)
{
    /* Get an unused property container, or allocate a new one as needed. */
    auto *props = context.mFreeContextProps.load(std::memory_order_acquire);
    if(!props)
    {
        context.allocContextProps();
        props = context.mFreeContextProps.load(std::memory_order_acquire);
    }
    ContextProps *next;
    do {
        next = props->next.load(std::memory_order_relaxed);
    } while(context.mFreeContextProps.compare_exchange_weak(props, next,
        std::memory_order_acq_rel, std::memory_order_acquire) == false);

    /* Copy in current property values. */
    const auto &listener = context.mListener;
    props->Position = listener.mPosition;
    props->Velocity = listener.mVelocity;
    props->OrientAt = listener.mOrientAt;
    props->OrientUp = listener.mOrientUp;
    props->Gain = listener.mGain;
    props->MetersPerUnit = listener.mMetersPerUnit;

    props->AirAbsorptionGainHF = context.mAirAbsorptionGainHF;
    props->DopplerFactor = context.mDopplerFactor;
    props->DopplerVelocity = context.mDopplerVelocity;
    props->SpeedOfSound = context.mSpeedOfSound;
#if ALSOFT_EAX
    props->DistanceFactor = context.eaxGetDistanceFactor();
#endif

    props->SourceDistanceModel = context.mSourceDistanceModel;
    props->mDistanceModel = context.mDistanceModel;

    /* Set the new container for updating internal parameters. */
    props = context.mParams.ContextUpdate.exchange(props, std::memory_order_acq_rel);
    if(props)
    {
        /* If there was an unused update container, put it back in the
         * freelist.
         */
        AtomicReplaceHead(context.mFreeContextProps, props);
    }
}
