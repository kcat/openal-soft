
#include "config.h"

#if ALSOFT_EAX
#include "al/eax/api.h"
#if HAVE_CXXMODULES
import eax.call;
import eax.effect;
import eax.exception;
import eax.validator;

#else

#include "al/eax/call.hpp"
#include "al/eax/effect.hpp"
#include "al/eax/exception.hpp"
#include "al/eax/validator.hpp"
#endif
#endif // ALSOFT_EAX

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.effects.handlers;
import alc.context;
import core.effects.base;
import format;
import gsl;
import numeric;
import opthelpers;

#else

#include <optional>
#include <stdexcept>
#include <string_view>
#include <variant>

#include "AL/al.h"
#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "alformat.hpp"
#include "core/effects/base.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {

enum class ModulatorParamI : ALenum {
    Frequency = AL_RING_MODULATOR_FREQUENCY,
    HighpassCutoff = AL_RING_MODULATOR_HIGHPASS_CUTOFF,
    Waveform = AL_RING_MODULATOR_WAVEFORM,
};
enum class ModulatorParamF : ALenum {
    Frequency = AL_RING_MODULATOR_FREQUENCY,
    HighpassCutoff = AL_RING_MODULATOR_HIGHPASS_CUTOFF,
};

constexpr auto WaveformFromEmum(ALenum value) noexcept -> std::optional<ModulatorWaveform>
{
    switch(value)
    {
    case AL_RING_MODULATOR_SINUSOID: return ModulatorWaveform::Sinusoid;
    case AL_RING_MODULATOR_SAWTOOTH: return ModulatorWaveform::Sawtooth;
    case AL_RING_MODULATOR_SQUARE: return ModulatorWaveform::Square;
    }
    return std::nullopt;
}
constexpr auto EnumFromWaveform(ModulatorWaveform type) -> ALenum
{
    switch(type)
    {
    case ModulatorWaveform::Sinusoid: return AL_RING_MODULATOR_SINUSOID;
    case ModulatorWaveform::Sawtooth: return AL_RING_MODULATOR_SAWTOOTH;
    case ModulatorWaveform::Square: return AL_RING_MODULATOR_SQUARE;
    }
    throw std::runtime_error{al::format("Invalid modulator waveform: {}",
        al::to_underlying(type))};
}

} // namespace

void ModulatorEffectHandler::SetParami(al::Context& context, ModulatorProps &props, ALenum param, int val)
{
    switch(ModulatorParamI{param})
    {
    case ModulatorParamI::Frequency:
    case ModulatorParamI::HighpassCutoff:
        SetParamf(context, props, param, gsl::narrow_cast<float>(val));
        return;

    case ModulatorParamI::Waveform:
        if(auto const formopt = WaveformFromEmum(val))
            props.Waveform = *formopt;
        else
            context.throw_error(AL_INVALID_VALUE, "Invalid modulator waveform: {:#04x}",
                as_unsigned(val));
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator integer property {:#04x}",
        as_unsigned(param));
}
void ModulatorEffectHandler::SetParamiv(al::Context& context, ModulatorProps &props, ALenum param, const int *vals)
{ SetParami(context, props, param, *vals); }

void ModulatorEffectHandler::SetParamf(al::Context& context, ModulatorProps &props, ALenum param, float val)
{
    switch(ModulatorParamF{param})
    {
    case ModulatorParamF::Frequency:
        if(!(val >= AL_RING_MODULATOR_MIN_FREQUENCY && val <= AL_RING_MODULATOR_MAX_FREQUENCY))
            context.throw_error(AL_INVALID_VALUE, "Modulator frequency out of range: {:f}", val);
        props.Frequency = val;
        return;

    case ModulatorParamF::HighpassCutoff:
        if(!(val >= AL_RING_MODULATOR_MIN_HIGHPASS_CUTOFF && val <= AL_RING_MODULATOR_MAX_HIGHPASS_CUTOFF))
            context.throw_error(AL_INVALID_VALUE, "Modulator high-pass cutoff out of range: {:f}",
                val);
        props.HighPassCutoff = val;
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator float property {:#04x}",
        as_unsigned(param));
}
void ModulatorEffectHandler::SetParamfv(al::Context& context, ModulatorProps &props, ALenum param, const float *vals)
{ SetParamf(context, props, param, *vals); }

void ModulatorEffectHandler::GetParami(al::Context& context, const ModulatorProps &props, ALenum param, int *val)
{
    switch(ModulatorParamI{param})
    {
    case ModulatorParamI::Frequency: *val = gsl::narrow_cast<int>(props.Frequency); return;
    case ModulatorParamI::HighpassCutoff:
        *val = gsl::narrow_cast<int>(props.HighPassCutoff);
        return;
    case ModulatorParamI::Waveform: *val = EnumFromWaveform(props.Waveform); return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator integer property {:#04x}",
        as_unsigned(param));
}
void ModulatorEffectHandler::GetParamiv(al::Context& context, const ModulatorProps &props, ALenum param, int *vals)
{ GetParami(context, props, param, vals); }
void ModulatorEffectHandler::GetParamf(al::Context& context, const ModulatorProps &props, ALenum param, float *val)
{
    switch(ModulatorParamF{param})
    {
    case ModulatorParamF::Frequency: *val = props.Frequency; return;
    case ModulatorParamF::HighpassCutoff: *val = props.HighPassCutoff; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator float property {:#04x}",
        as_unsigned(param));
}
void ModulatorEffectHandler::GetParamfv(al::Context& context, const ModulatorProps &props, ALenum param, float *vals)
{ GetParamf(context, props, param, vals); }


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxModulatorException final : EaxException {
    explicit EaxModulatorException(std::string_view const message)
        : EaxException{"EAX_RING_MODULATOR_EFFECT", message}
    { }
};

struct FrequencyValidator {
    void operator()(float const flFrequency) const
    {
        eax_validate_range<EaxModulatorException>(
            "Frequency",
            flFrequency,
            EAXRINGMODULATOR_MINFREQUENCY,
            EAXRINGMODULATOR_MAXFREQUENCY);
    }
}; // FrequencyValidator

struct HighPassCutOffValidator {
    void operator()(float const flHighPassCutOff) const
    {
        eax_validate_range<EaxModulatorException>(
            "High-Pass Cutoff",
            flHighPassCutOff,
            EAXRINGMODULATOR_MINHIGHPASSCUTOFF,
            EAXRINGMODULATOR_MAXHIGHPASSCUTOFF);
    }
}; // HighPassCutOffValidator

struct WaveformValidator {
    void operator()(eax_ulong const ulWaveform) const
    {
        eax_validate_range<EaxModulatorException>(
            "Waveform",
            ulWaveform,
            EAXRINGMODULATOR_MINWAVEFORM,
            EAXRINGMODULATOR_MAXWAVEFORM);
    }
}; // WaveformValidator

struct AllValidator {
    void operator()(const EAXRINGMODULATORPROPERTIES& all) const
    {
        FrequencyValidator{}(all.flFrequency);
        HighPassCutOffValidator{}(all.flHighPassCutOff);
        WaveformValidator{}(all.ulWaveform);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxModulatorCommitter::fail(std::string_view const message)
{ throw EaxModulatorException{message}; }

template<>
auto EaxModulatorCommitter::commit(const EAXRINGMODULATORPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXRINGMODULATORPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    static constexpr auto get_waveform = [](eax_ulong const form)
    {
        switch(form)
        {
        case EAX_RINGMODULATOR_SINUSOID: return ModulatorWaveform::Sinusoid;
        case EAX_RINGMODULATOR_SAWTOOTH: return ModulatorWaveform::Sawtooth;
        case EAX_RINGMODULATOR_SQUARE: return ModulatorWaveform::Square;
        default: break;
        }
        return ModulatorWaveform::Sinusoid;
    };

    mEaxProps = props;
    mAlProps = ModulatorProps{
        .Frequency = props.flFrequency,
        .HighPassCutoff = props.flHighPassCutOff,
        .Waveform = get_waveform(props.ulWaveform)};

    return true;
}

template<>
void EaxModulatorCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXRINGMODULATORPROPERTIES{
        .flFrequency = EAXRINGMODULATOR_DEFAULTFREQUENCY,
        .flHighPassCutOff = EAXRINGMODULATOR_DEFAULTHIGHPASSCUTOFF,
        .ulWaveform = EAXRINGMODULATOR_DEFAULTWAVEFORM};
}

template<>
void EaxModulatorCommitter::Get(const EaxCall &call, const EAXRINGMODULATORPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXRINGMODULATOR_NONE: break;
    case EAXRINGMODULATOR_ALLPARAMETERS: call.store(props); break;
    case EAXRINGMODULATOR_FREQUENCY: call.store(props.flFrequency); break;
    case EAXRINGMODULATOR_HIGHPASSCUTOFF: call.store(props.flHighPassCutOff); break;
    case EAXRINGMODULATOR_WAVEFORM: call.store(props.ulWaveform); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxModulatorCommitter::Set(const EaxCall &call, EAXRINGMODULATORPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXRINGMODULATOR_NONE: break;
    case EAXRINGMODULATOR_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXRINGMODULATOR_FREQUENCY: defer<FrequencyValidator>(call, props.flFrequency); break;
    case EAXRINGMODULATOR_HIGHPASSCUTOFF: defer<HighPassCutOffValidator>(call, props.flHighPassCutOff); break;
    case EAXRINGMODULATOR_WAVEFORM: defer<WaveformValidator>(call, props.ulWaveform); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
