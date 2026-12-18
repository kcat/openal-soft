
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
import format;
import core.effects.base;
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

enum class VMorpherParamI : ALenum {
    PhonemeA = AL_VOCAL_MORPHER_PHONEMEA,
    PhonemeACoarseTuning = AL_VOCAL_MORPHER_PHONEMEA_COARSE_TUNING,
    PhonemeB = AL_VOCAL_MORPHER_PHONEMEB,
    PhonemeBCoarseTuning = AL_VOCAL_MORPHER_PHONEMEB_COARSE_TUNING,
    Waveform = AL_VOCAL_MORPHER_WAVEFORM,
};
enum class VMorpherParamF : ALenum {
    Rate = AL_VOCAL_MORPHER_RATE,
};

[[nodiscard]] constexpr
auto NumValsFromProp(VMorpherParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case VMorpherParamI::PhonemeA:
    case VMorpherParamI::PhonemeACoarseTuning:
    case VMorpherParamI::PhonemeB:
    case VMorpherParamI::PhonemeBCoarseTuning:
    case VMorpherParamI::Waveform:
        return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(VMorpherParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case VMorpherParamF::Rate: return 1;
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


constexpr std::optional<VMorpherPhenome> PhenomeFromEnum(ALenum val) noexcept
{
#define HANDLE_PHENOME(x) case AL_VOCAL_MORPHER_PHONEME_ ## x: return VMorpherPhenome::x
    switch(val)
    {
    HANDLE_PHENOME(A);
    HANDLE_PHENOME(E);
    HANDLE_PHENOME(I);
    HANDLE_PHENOME(O);
    HANDLE_PHENOME(U);
    HANDLE_PHENOME(AA);
    HANDLE_PHENOME(AE);
    HANDLE_PHENOME(AH);
    HANDLE_PHENOME(AO);
    HANDLE_PHENOME(EH);
    HANDLE_PHENOME(ER);
    HANDLE_PHENOME(IH);
    HANDLE_PHENOME(IY);
    HANDLE_PHENOME(UH);
    HANDLE_PHENOME(UW);
    HANDLE_PHENOME(B);
    HANDLE_PHENOME(D);
    HANDLE_PHENOME(F);
    HANDLE_PHENOME(G);
    HANDLE_PHENOME(J);
    HANDLE_PHENOME(K);
    HANDLE_PHENOME(L);
    HANDLE_PHENOME(M);
    HANDLE_PHENOME(N);
    HANDLE_PHENOME(P);
    HANDLE_PHENOME(R);
    HANDLE_PHENOME(S);
    HANDLE_PHENOME(T);
    HANDLE_PHENOME(V);
    HANDLE_PHENOME(Z);
    }
    return std::nullopt;
#undef HANDLE_PHENOME
}
constexpr ALenum EnumFromPhenome(VMorpherPhenome phenome)
{
#define HANDLE_PHENOME(x) case VMorpherPhenome::x: return AL_VOCAL_MORPHER_PHONEME_ ## x
    switch(phenome)
    {
    HANDLE_PHENOME(A);
    HANDLE_PHENOME(E);
    HANDLE_PHENOME(I);
    HANDLE_PHENOME(O);
    HANDLE_PHENOME(U);
    HANDLE_PHENOME(AA);
    HANDLE_PHENOME(AE);
    HANDLE_PHENOME(AH);
    HANDLE_PHENOME(AO);
    HANDLE_PHENOME(EH);
    HANDLE_PHENOME(ER);
    HANDLE_PHENOME(IH);
    HANDLE_PHENOME(IY);
    HANDLE_PHENOME(UH);
    HANDLE_PHENOME(UW);
    HANDLE_PHENOME(B);
    HANDLE_PHENOME(D);
    HANDLE_PHENOME(F);
    HANDLE_PHENOME(G);
    HANDLE_PHENOME(J);
    HANDLE_PHENOME(K);
    HANDLE_PHENOME(L);
    HANDLE_PHENOME(M);
    HANDLE_PHENOME(N);
    HANDLE_PHENOME(P);
    HANDLE_PHENOME(R);
    HANDLE_PHENOME(S);
    HANDLE_PHENOME(T);
    HANDLE_PHENOME(V);
    HANDLE_PHENOME(Z);
    }
    throw std::runtime_error{al::format("Invalid phenome: {}", al::to_underlying(phenome))};
#undef HANDLE_PHENOME
}

constexpr std::optional<VMorpherWaveform> WaveformFromEmum(ALenum value) noexcept
{
    switch(value)
    {
    case AL_VOCAL_MORPHER_WAVEFORM_SINUSOID: return VMorpherWaveform::Sinusoid;
    case AL_VOCAL_MORPHER_WAVEFORM_TRIANGLE: return VMorpherWaveform::Triangle;
    case AL_VOCAL_MORPHER_WAVEFORM_SAWTOOTH: return VMorpherWaveform::Sawtooth;
    }
    return std::nullopt;
}
constexpr ALenum EnumFromWaveform(VMorpherWaveform type)
{
    switch(type)
    {
    case VMorpherWaveform::Sinusoid: return AL_VOCAL_MORPHER_WAVEFORM_SINUSOID;
    case VMorpherWaveform::Triangle: return AL_VOCAL_MORPHER_WAVEFORM_TRIANGLE;
    case VMorpherWaveform::Sawtooth: return AL_VOCAL_MORPHER_WAVEFORM_SAWTOOTH;
    }
    throw std::runtime_error{al::format("Invalid vocal morpher waveform: {}",
        al::to_underlying(type))};
}

} // namespace

auto VmorpherEffectHandler::SetParam(al::Context& context, VmorpherProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, VMorpherParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(VMorpherParamI{param})
    {
    case VMorpherParamI::PhonemeA:
        CheckSize(1);
        if(auto const phenomeopt = PhenomeFromEnum(values[0]))
            props.PhonemeA = *phenomeopt;
        else
            context.throw_error(AL_INVALID_VALUE,
                "Vocal morpher phoneme-a out of range: {:#04x}", as_unsigned(values[0]));
        return;

    case VMorpherParamI::PhonemeACoarseTuning:
        CheckSize(1);
        if(!(values[0] >= AL_VOCAL_MORPHER_MIN_PHONEMEA_COARSE_TUNING
            and values[0] <= AL_VOCAL_MORPHER_MAX_PHONEMEA_COARSE_TUNING))
            context.throw_error(AL_INVALID_VALUE,
                "Vocal morpher phoneme-a coarse tuning out of range");
        props.PhonemeACoarseTuning = values[0];
        return;

    case VMorpherParamI::PhonemeB:
        CheckSize(1);
        if(auto const phenomeopt = PhenomeFromEnum(values[0]))
            props.PhonemeB = *phenomeopt;
        else
            context.throw_error(AL_INVALID_VALUE,
                "Vocal morpher phoneme-b out of range: {:#04x}", as_unsigned(values[0]));
        return;

    case VMorpherParamI::PhonemeBCoarseTuning:
        CheckSize(1);
        if(!(values[0] >= AL_VOCAL_MORPHER_MIN_PHONEMEB_COARSE_TUNING
            and values[0] <= AL_VOCAL_MORPHER_MAX_PHONEMEB_COARSE_TUNING))
            context.throw_error(AL_INVALID_VALUE,
                "Vocal morpher phoneme-b coarse tuning out of range");
        props.PhonemeBCoarseTuning = values[0];
        return;

    case VMorpherParamI::Waveform:
        CheckSize(1);
        if(auto const formopt = WaveformFromEmum(values[0]))
            props.Waveform = *formopt;
        else
            context.throw_error(AL_INVALID_VALUE, "Vocal morpher waveform out of range: {:#04x}",
                as_unsigned(values[0]));
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid vocal morpher effect integer property {:#04x}",
        as_unsigned(param));
}
auto VmorpherEffectHandler::SetParam(al::Context& context, VmorpherProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, VMorpherParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(VMorpherParamF{param})
    {
    case VMorpherParamF::Rate:
        CheckSize(1);
        if(!(values[0] >= AL_VOCAL_MORPHER_MIN_RATE and values[0] <= AL_VOCAL_MORPHER_MAX_RATE))
            context.throw_error(AL_INVALID_VALUE, "Vocal morpher rate out of range");
        props.Rate = values[0];
        return;
}
    context.throw_error(AL_INVALID_ENUM, "Invalid vocal morpher effect float property {:#04x}",
        as_unsigned(param));
}

auto VmorpherEffectHandler::GetParam(al::Context& context, VmorpherProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, VMorpherParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(VMorpherParamI{param})
    {
    case VMorpherParamI::PhonemeA:
        CheckSize(1);
        values[0] = EnumFromPhenome(props.PhonemeA);
        return;
    case VMorpherParamI::PhonemeACoarseTuning:
        CheckSize(1);
        values[0] = props.PhonemeACoarseTuning;
        return;
    case VMorpherParamI::PhonemeB:
        CheckSize(1);
        values[0] = EnumFromPhenome(props.PhonemeB);
        return;
    case VMorpherParamI::PhonemeBCoarseTuning:
        CheckSize(1);
        values[0] = props.PhonemeBCoarseTuning;
        return;
    case VMorpherParamI::Waveform:
        CheckSize(1);
        values[0] = EnumFromWaveform(props.Waveform);
        return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid vocal morpher effect integer property {:#04x}",
        as_unsigned(param));
}
auto VmorpherEffectHandler::GetParam(al::Context& context, VmorpherProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count) -> void
{
    auto const values = span_from(vals, count, VMorpherParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(VMorpherParamF{param})
    {
    case VMorpherParamF::Rate: CheckSize(1); values[0] = props.Rate; return;
    }
    context.throw_error(AL_INVALID_ENUM, "Invalid vocal morpher effect float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxVocalMorpherException final : EaxException {
    explicit EaxVocalMorpherException(std::string_view const message)
        : EaxException{"EAX_VOCAL_MORPHER_EFFECT", message}
    { }
};

struct PhonemeAValidator {
    void operator()(eax_ulong const ulPhonemeA) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Phoneme A",
            ulPhonemeA,
            EAXVOCALMORPHER_MINPHONEMEA,
            EAXVOCALMORPHER_MAXPHONEMEA);
    }
}; // PhonemeAValidator

struct PhonemeACoarseTuningValidator {
    void operator()(eax_long const lPhonemeACoarseTuning) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Phoneme A Coarse Tuning",
            lPhonemeACoarseTuning,
            EAXVOCALMORPHER_MINPHONEMEACOARSETUNING,
            EAXVOCALMORPHER_MAXPHONEMEACOARSETUNING);
    }
}; // PhonemeACoarseTuningValidator

struct PhonemeBValidator {
    void operator()(eax_ulong const ulPhonemeB) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Phoneme B",
            ulPhonemeB,
            EAXVOCALMORPHER_MINPHONEMEB,
            EAXVOCALMORPHER_MAXPHONEMEB);
    }
}; // PhonemeBValidator

struct PhonemeBCoarseTuningValidator {
    void operator()(eax_long const lPhonemeBCoarseTuning) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Phoneme B Coarse Tuning",
            lPhonemeBCoarseTuning,
            EAXVOCALMORPHER_MINPHONEMEBCOARSETUNING,
            EAXVOCALMORPHER_MAXPHONEMEBCOARSETUNING);
    }
}; // PhonemeBCoarseTuningValidator

struct WaveformValidator {
    void operator()(eax_ulong const ulWaveform) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Waveform",
            ulWaveform,
            EAXVOCALMORPHER_MINWAVEFORM,
            EAXVOCALMORPHER_MAXWAVEFORM);
    }
}; // WaveformValidator

struct RateValidator {
    void operator()(float const flRate) const
    {
        eax_validate_range<EaxVocalMorpherException>(
            "Rate",
            flRate,
            EAXVOCALMORPHER_MINRATE,
            EAXVOCALMORPHER_MAXRATE);
    }
}; // RateValidator

struct AllValidator {
    void operator()(const EAXVOCALMORPHERPROPERTIES& all) const
    {
        PhonemeAValidator{}(all.ulPhonemeA);
        PhonemeACoarseTuningValidator{}(all.lPhonemeACoarseTuning);
        PhonemeBValidator{}(all.ulPhonemeB);
        PhonemeBCoarseTuningValidator{}(all.lPhonemeBCoarseTuning);
        WaveformValidator{}(all.ulWaveform);
        RateValidator{}(all.flRate);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxVocalMorpherCommitter::fail(std::string_view const message)
{ throw EaxVocalMorpherException{message}; }

template<>
auto EaxVocalMorpherCommitter::commit(const EAXVOCALMORPHERPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXVOCALMORPHERPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    static constexpr auto get_phoneme = [](eax_ulong const phoneme) noexcept
    {
#define HANDLE_PHENOME(x) case EAX_VOCALMORPHER_PHONEME_##x: return VMorpherPhenome::x
        switch(phoneme)
        {
        HANDLE_PHENOME(A);
        HANDLE_PHENOME(E);
        HANDLE_PHENOME(I);
        HANDLE_PHENOME(O);
        HANDLE_PHENOME(U);
        HANDLE_PHENOME(AA);
        HANDLE_PHENOME(AE);
        HANDLE_PHENOME(AH);
        HANDLE_PHENOME(AO);
        HANDLE_PHENOME(EH);
        HANDLE_PHENOME(ER);
        HANDLE_PHENOME(IH);
        HANDLE_PHENOME(IY);
        HANDLE_PHENOME(UH);
        HANDLE_PHENOME(UW);
        HANDLE_PHENOME(B);
        HANDLE_PHENOME(D);
        HANDLE_PHENOME(F);
        HANDLE_PHENOME(G);
        HANDLE_PHENOME(J);
        HANDLE_PHENOME(K);
        HANDLE_PHENOME(L);
        HANDLE_PHENOME(M);
        HANDLE_PHENOME(N);
        HANDLE_PHENOME(P);
        HANDLE_PHENOME(R);
        HANDLE_PHENOME(S);
        HANDLE_PHENOME(T);
        HANDLE_PHENOME(V);
        HANDLE_PHENOME(Z);
        default: break;
        }
        return VMorpherPhenome::A;
#undef HANDLE_PHENOME
    };
    static constexpr auto get_waveform = [](eax_ulong const form) noexcept
    {
        switch(form)
        {
        case EAX_VOCALMORPHER_SINUSOID: return VMorpherWaveform::Sinusoid;
        case EAX_VOCALMORPHER_TRIANGLE: return VMorpherWaveform::Triangle;
        case EAX_VOCALMORPHER_SAWTOOTH: return VMorpherWaveform::Sawtooth;
        default: break;
        }
        return VMorpherWaveform::Sinusoid;
    };

    mEaxProps = props;
    mAlProps = VmorpherProps{
        .Rate = props.flRate,
        .PhonemeA = get_phoneme(props.ulPhonemeA),
        .PhonemeB = get_phoneme(props.ulPhonemeB),
        .PhonemeACoarseTuning = gsl::narrow_cast<int>(props.lPhonemeACoarseTuning),
        .PhonemeBCoarseTuning = gsl::narrow_cast<int>(props.lPhonemeBCoarseTuning),
        .Waveform = get_waveform(props.ulWaveform)};

    return true;
}

template<>
void EaxVocalMorpherCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXVOCALMORPHERPROPERTIES{
        .ulPhonemeA = EAXVOCALMORPHER_DEFAULTPHONEMEA,
        .lPhonemeACoarseTuning = EAXVOCALMORPHER_DEFAULTPHONEMEACOARSETUNING,
        .ulPhonemeB = EAXVOCALMORPHER_DEFAULTPHONEMEB,
        .lPhonemeBCoarseTuning = EAXVOCALMORPHER_DEFAULTPHONEMEBCOARSETUNING,
        .ulWaveform = EAXVOCALMORPHER_DEFAULTWAVEFORM,
        .flRate = EAXVOCALMORPHER_DEFAULTRATE};
}

template<>
void EaxVocalMorpherCommitter::Get(const EaxCall &call, const EAXVOCALMORPHERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXVOCALMORPHER_NONE: break;
    case EAXVOCALMORPHER_ALLPARAMETERS: call.store(props); break;
    case EAXVOCALMORPHER_PHONEMEA: call.store(props.ulPhonemeA); break;
    case EAXVOCALMORPHER_PHONEMEACOARSETUNING: call.store(props.lPhonemeACoarseTuning); break;
    case EAXVOCALMORPHER_PHONEMEB: call.store(props.ulPhonemeB); break;
    case EAXVOCALMORPHER_PHONEMEBCOARSETUNING: call.store(props.lPhonemeBCoarseTuning); break;
    case EAXVOCALMORPHER_WAVEFORM: call.store(props.ulWaveform); break;
    case EAXVOCALMORPHER_RATE: call.store(props.flRate); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxVocalMorpherCommitter::Set(const EaxCall &call, EAXVOCALMORPHERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXVOCALMORPHER_NONE: break;
    case EAXVOCALMORPHER_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXVOCALMORPHER_PHONEMEA: defer<PhonemeAValidator>(call, props.ulPhonemeA); break;
    case EAXVOCALMORPHER_PHONEMEACOARSETUNING: defer<PhonemeACoarseTuningValidator>(call, props.lPhonemeACoarseTuning); break;
    case EAXVOCALMORPHER_PHONEMEB: defer<PhonemeBValidator>(call, props.ulPhonemeB); break;
    case EAXVOCALMORPHER_PHONEMEBCOARSETUNING: defer<PhonemeBCoarseTuningValidator>(call, props.lPhonemeBCoarseTuning); break;
    case EAXVOCALMORPHER_WAVEFORM: defer<WaveformValidator>(call, props.ulWaveform); break;
    case EAXVOCALMORPHER_RATE: defer<RateValidator>(call, props.flRate); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
