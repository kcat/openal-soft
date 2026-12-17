
#include "config.h"

#include "alc/inprogext.h"

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.effects.handlers;
import alc.context;
import core.effects.base;
import numeric;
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
#include "zudl.hpp"
#endif


namespace {
    enum class ConvolutionParamF : ALenum {
        Orientation = AL_CONVOLUTION_ORIENTATION_SOFT,
    };
}

void ConvolutionEffectHandler::SetParami(al::Context& context, ConvolutionProps& /*props*/, ALenum param, int /*val*/)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect integer property {:#04x}", as_unsigned(param)); }
void ConvolutionEffectHandler::SetParamiv(al::Context& context, ConvolutionProps &props, ALenum param, const int *vals)
{ SetParami(context, props, param, *vals); }

void ConvolutionEffectHandler::SetParamf(al::Context& context, ConvolutionProps& /*props*/, ALenum param, float /*val*/)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect float property {:#04x}", as_unsigned(param)); }
void ConvolutionEffectHandler::SetParamfv(al::Context& context, ConvolutionProps &props, ALenum param, const float *values)
{
    static constexpr auto is_finite = [](float const val) -> bool { return std::isfinite(val); };

    switch(ConvolutionParamF{param})
    {
    case ConvolutionParamF::Orientation:
        const auto vals = std::span{values, 6_uz};
        if(!std::ranges::all_of(vals, is_finite))
            context.throw_error(AL_INVALID_VALUE, "Convolution orientation out of range", param);

        std::copy_n(vals.begin(), props.OrientAt.size(), props.OrientAt.begin());
        std::copy_n(vals.begin()+3, props.OrientUp.size(), props.OrientUp.begin());
        return;
    }

    SetParamf(context, props, param, *values);
}

void ConvolutionEffectHandler::GetParami(al::Context& context, const ConvolutionProps& /*props*/, ALenum param, int* /*val*/)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect integer property {:#04x}", as_unsigned(param)); }
void ConvolutionEffectHandler::GetParamiv(al::Context& context, const ConvolutionProps &props, ALenum param, int *vals)
{ GetParami(context, props, param, vals); }

void ConvolutionEffectHandler::GetParamf(al::Context& context, const ConvolutionProps& /*props*/, ALenum param, float* /*val*/)
{ context.throw_error(AL_INVALID_ENUM, "Invalid convolution effect float property {:#04x}", as_unsigned(param)); }
void ConvolutionEffectHandler::GetParamfv(al::Context& context, const ConvolutionProps &props, ALenum param, float *values)
{
    switch(ConvolutionParamF{param})
    {
    case ConvolutionParamF::Orientation:
        const auto vals = std::span{values, 6_uz};
        const auto oiter = std::ranges::copy(props.OrientAt, vals.begin()).out;
        std::ranges::copy(props.OrientUp, oiter);
        return;
    }

    GetParamf(context, props, param, values);
}
