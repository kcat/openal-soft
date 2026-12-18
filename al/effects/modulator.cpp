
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

[[nodiscard]] constexpr
auto NumValsFromProp(ModulatorParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case ModulatorParamI::Frequency:
    case ModulatorParamI::HighpassCutoff:
    case ModulatorParamI::Waveform:
        return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(ModulatorParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case ModulatorParamF::Frequency:
    case ModulatorParamF::HighpassCutoff:
        return 1;
    }
    return 0;
}

[[nodiscard]] constexpr
auto span_from(auto*const vals, std::optional<std::size_t> const& count, auto const param) noexcept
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

void ModulatorEffectHandler::SetParam(al::Context& context, ModulatorProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ModulatorParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ModulatorParamI{param})
    {
    case ModulatorParamI::Frequency:
    case ModulatorParamI::HighpassCutoff:
        {
            CheckSize(1);
            auto const fvals = std::array{gsl::narrow_cast<float>(values[0])};
            SetParam(context, props, param, fvals.data(), fvals.size());
            return;
        }

    case ModulatorParamI::Waveform:
        CheckSize(1);
        if(auto const formopt = WaveformFromEmum(values[0]))
            props.Waveform = *formopt;
        else
            context.throw_error(AL_INVALID_VALUE, "Invalid modulator waveform: {:#04x}",
                as_unsigned(values[0]));
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator integer property {:#04x}",
        as_unsigned(param));
}

void ModulatorEffectHandler::SetParam(al::Context& context, ModulatorProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ModulatorParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ModulatorParamF{param})
    {
    case ModulatorParamF::Frequency:
        CheckSize(1);
        if(!(values[0] >= AL_RING_MODULATOR_MIN_FREQUENCY
            and values[0] <= AL_RING_MODULATOR_MAX_FREQUENCY))
            context.throw_error(AL_INVALID_VALUE, "Modulator frequency out of range: {:f}",
                values[0]);
        props.Frequency = values[0];
        return;

    case ModulatorParamF::HighpassCutoff:
        CheckSize(1);
        if(!(values[0] >= AL_RING_MODULATOR_MIN_HIGHPASS_CUTOFF
            and values[0] <= AL_RING_MODULATOR_MAX_HIGHPASS_CUTOFF))
            context.throw_error(AL_INVALID_VALUE, "Modulator high-pass cutoff out of range: {:f}",
                values[0]);
        props.HighPassCutoff = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator float property {:#04x}",
        as_unsigned(param));
}

void ModulatorEffectHandler::GetParam(al::Context& context, ModulatorProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ModulatorParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ModulatorParamI{param})
    {
    case ModulatorParamI::Frequency:
        CheckSize(1);
        values[0] = gsl::narrow_cast<int>(props.Frequency);
        return;
    case ModulatorParamI::HighpassCutoff:
        CheckSize(1);
        values[0] = gsl::narrow_cast<int>(props.HighPassCutoff);
        return;
    case ModulatorParamI::Waveform:
        CheckSize(1);
        values[0] = EnumFromWaveform(props.Waveform);
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator integer property {:#04x}",
        as_unsigned(param));
}

void ModulatorEffectHandler::GetParam(al::Context& context, ModulatorProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ModulatorParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ModulatorParamF{param})
    {
    case ModulatorParamF::Frequency: CheckSize(1); values[0] = props.Frequency; return;
    case ModulatorParamF::HighpassCutoff: CheckSize(1); values[0] = props.HighPassCutoff; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid modulator float property {:#04x}",
        as_unsigned(param));
}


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
