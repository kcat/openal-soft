
#include "config.h"

#include "alc/inprogext.h"

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.effects.handlers;
import alc.context;
import core.effects.base;
import numeric;
import opthelpers;
import zudl;

#else

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <variant>

#include "AL/al.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "numeric.hpp"
#include "opthelpers.hpp"
#include "zudl.hpp"
#endif


namespace {
    enum class ConvolutionParamF : ALenum {
        Orientation = AL_CONVOLUTION_ORIENTATION_SOFT,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(ConvolutionParamF const param) noexcept -> unsigned
    {
        switch(param)
        {
        case ConvolutionParamF::Orientation: return 6;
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

void ConvolutionEffectHandler::SetParam(al::Context& context, ConvolutionProps&, ALenum const param, int const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect integer property {:#04x}", as_unsigned(param)); }

void ConvolutionEffectHandler::SetParam(al::Context& context, ConvolutionProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ConvolutionParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ConvolutionParamF{param})
    {
    case ConvolutionParamF::Orientation:
        CheckSize(6);
        if(!std::ranges::all_of(values.first(6), [](float const f) { return std::isfinite(f); }))
            context.throw_error(AL_INVALID_VALUE, "Convolution orientation out of range", param);

        std::copy_n(values.begin(), props.OrientAt.size(), props.OrientAt.begin());
        std::copy_n(values.begin()+3, props.OrientUp.size(), props.OrientUp.begin());
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect float property {:#04x}",
        as_unsigned(param));
}

void ConvolutionEffectHandler::GetParam(al::Context& context, ConvolutionProps const&, ALenum const param, int*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect integer property {:#04x}", as_unsigned(param)); }

void ConvolutionEffectHandler::GetParam(al::Context& context, ConvolutionProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ConvolutionParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ConvolutionParamF{param})
    {
    case ConvolutionParamF::Orientation:
        CheckSize(6);
        const auto oiter = std::ranges::copy(props.OrientAt, values.begin()).out;
        std::ranges::copy(props.OrientUp, oiter);
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect float property {:#04x}",
        as_unsigned(param));
}
