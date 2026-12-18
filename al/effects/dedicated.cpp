
#include "config.h"

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.effects.handlers;
import alc.context;
import core.effects.base;
import numeric;
import opthelpers;

#else

#include <cmath>
#include <variant>

#include "AL/al.h"
#include "AL/alext.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {
    enum class DedicatedDialogParamF : ALenum {
        Gain = AL_DEDICATED_GAIN,
    };
    enum class DedicatedLfeParamF : ALenum {
        Gain = AL_DEDICATED_GAIN,
    };

    template<typename T> [[nodiscard]] constexpr
    auto NumValsFromProp(T) noexcept -> unsigned = delete;

    template<> [[nodiscard]] constexpr
    auto NumValsFromProp(DedicatedDialogParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case DedicatedDialogParamF::Gain: return 1;
        }
        return 0;
    }
    template<> [[nodiscard]] constexpr
    auto NumValsFromProp(DedicatedLfeParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case DedicatedLfeParamF::Gain: return 1;
        }
        return 0;
    }

    [[nodiscard]] constexpr
    auto span_from(auto*const vals, std::optional<std::size_t> const& count, auto const param)
        noexcept
    {
        return std::span{vals, count.value_or(
            al::assign_result{[param]{ return NumValsFromProp(param); }})};
    }

    template<typename T> [[nodiscard]] constexpr
    auto GetSizeChecker(al::Context& context, ALenum const prop, std::span<T> const values)
    {
        return [=,&context](std::size_t const expect) -> void
        {
            if(values.size() >= expect) [[likely]] return;
            context.throw_error(AL_INVALID_ENUM, "Property {:#04x} expects {} value{}, got {}",
                as_unsigned(prop), expect, (expect==1) ? "" : "s", values.size());
        };
    }
}

void DedicatedDialogEffectHandler::SetParam(al::Context& context, DedicatedProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid dedicated integer property {:#04x}", as_unsigned(param)); }
void DedicatedDialogEffectHandler::SetParam(al::Context& context, DedicatedProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DedicatedDialogParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DedicatedDialogParamF{param})
    {
    case DedicatedDialogParamF::Gain:
        CheckSize(1);
        if(!(values[0] >= 0.0f && std::isfinite(values[0])))
            context.throw_error(AL_INVALID_VALUE, "Dedicated gain out of range");
        props.Gain = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid dedicated float property {:#04x}",
        as_unsigned(param));
}

void DedicatedDialogEffectHandler::GetParam(al::Context& context, DedicatedProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid dedicated integer property {:#04x}", as_unsigned(param)); }
void DedicatedDialogEffectHandler::GetParam(al::Context& context, DedicatedProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DedicatedDialogParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DedicatedDialogParamF{param})
    {
    case DedicatedDialogParamF::Gain: CheckSize(1); values[0] = props.Gain; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid dedicated float property {:#04x}",
        as_unsigned(param));
}


void DedicatedLfeEffectHandler::SetParam(al::Context& context, DedicatedProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid dedicated integer property {:#04x}", as_unsigned(param)); }
void DedicatedLfeEffectHandler::SetParam(al::Context& context, DedicatedProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DedicatedLfeParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DedicatedLfeParamF{param})
    {
    case DedicatedLfeParamF::Gain:
        CheckSize(1);
        if(!(values[0] >= 0.0f and std::isfinite(values[0])))
            context.throw_error(AL_INVALID_VALUE, "Dedicated gain out of range");
        props.Gain = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid dedicated float property {:#04x}",
        as_unsigned(param));
}

void DedicatedLfeEffectHandler::GetParam(al::Context& context, DedicatedProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid dedicated integer property {:#04x}", as_unsigned(param)); }
void DedicatedLfeEffectHandler::GetParam(al::Context& context, DedicatedProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, DedicatedLfeParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(DedicatedLfeParamF{param})
    {
    case DedicatedLfeParamF::Gain: CheckSize(1); values[0] = props.Gain; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid dedicated float property {:#04x}",
        as_unsigned(param));
}
