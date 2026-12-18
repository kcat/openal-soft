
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
import gsl;
import numeric;
import opthelpers;

#else

#include <string_view>
#include <variant>

#include "AL/al.h"
#include "AL/efx.h"

#include "al/effects/handlers.hpp"
#include "alc/context.hpp"
#include "core/effects/base.hpp"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {
    enum class PShifterParamI : ALenum {
        CoarseTune = AL_PITCH_SHIFTER_COARSE_TUNE,
        FineTune = AL_PITCH_SHIFTER_FINE_TUNE,
    };

    [[nodiscard]] constexpr
    auto NumValsFromProp(PShifterParamI const param) noexcept -> unsigned
    {
        switch(param)
        {
        case PShifterParamI::CoarseTune:
        case PShifterParamI::FineTune:
            return 1;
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

void PshifterEffectHandler::SetParam(al::Context& context, PshifterProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, PShifterParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(PShifterParamI{param})
    {
    case PShifterParamI::CoarseTune:
        CheckSize(1);
        if(!(values[0] >= AL_PITCH_SHIFTER_MIN_COARSE_TUNE
            and values[0] <= AL_PITCH_SHIFTER_MAX_COARSE_TUNE))
            context.throw_error(AL_INVALID_VALUE, "Pitch shifter coarse tune out of range");
        props.CoarseTune = values[0];
        return;

    case PShifterParamI::FineTune:
        CheckSize(1);
        if(!(values[0] >= AL_PITCH_SHIFTER_MIN_FINE_TUNE
            and values[0] <= AL_PITCH_SHIFTER_MAX_FINE_TUNE))
            context.throw_error(AL_INVALID_VALUE, "Pitch shifter fine tune out of range");
        props.FineTune = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid pitch shifter integer property {:#04x}",
        as_unsigned(param));
}

void PshifterEffectHandler::SetParam(al::Context& context, PshifterProps&, ALenum const param, float const*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid pitch shifter float property {:#04x}", as_unsigned(param)); }

void PshifterEffectHandler::GetParam(al::Context& context, PshifterProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, PShifterParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(PShifterParamI{param})
    {
    case PShifterParamI::CoarseTune: CheckSize(1); values[0] = props.CoarseTune; return;
    case PShifterParamI::FineTune: CheckSize(1); values[0] = props.FineTune; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid pitch shifter integer property {:#04x}",
        as_unsigned(param));
}

void PshifterEffectHandler::GetParam(al::Context& context, PshifterProps const&, ALenum const param, float*, std::optional<std::size_t>)
{ context.throw_error(AL_INVALID_ENUM, "Invalid pitch shifter float property {:#04x}", as_unsigned(param)); }


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxPitchShifterException final : EaxException {
    explicit EaxPitchShifterException(std::string_view const message)
        : EaxException{"EAX_PITCH_SHIFTER_EFFECT", message}
    { }
};

struct CoarseTuneValidator {
    void operator()(eax_long const lCoarseTune) const
    {
        eax_validate_range<EaxPitchShifterException>(
            "Coarse Tune",
            lCoarseTune,
            EAXPITCHSHIFTER_MINCOARSETUNE,
            EAXPITCHSHIFTER_MAXCOARSETUNE);
    }
}; // CoarseTuneValidator

struct FineTuneValidator {
    void operator()(eax_long const lFineTune) const
    {
        eax_validate_range<EaxPitchShifterException>(
            "Fine Tune",
            lFineTune,
            EAXPITCHSHIFTER_MINFINETUNE,
            EAXPITCHSHIFTER_MAXFINETUNE);
    }
}; // FineTuneValidator

struct AllValidator {
    void operator()(const EAXPITCHSHIFTERPROPERTIES& all) const
    {
        CoarseTuneValidator{}(all.lCoarseTune);
        FineTuneValidator{}(all.lFineTune);
    }
}; // AllValidator

} // namespace

template<> [[noreturn]]
void EaxPitchShifterCommitter::fail(std::string_view const message)
{ throw EaxPitchShifterException{message}; }

template<>
auto EaxPitchShifterCommitter::commit(const EAXPITCHSHIFTERPROPERTIES &props) const -> bool
{
    if(auto *cur = std::get_if<EAXPITCHSHIFTERPROPERTIES>(&mEaxProps); cur && *cur == props)
        return false;

    mEaxProps = props;
    mAlProps = PshifterProps{
        .CoarseTune = gsl::narrow_cast<int>(props.lCoarseTune),
        .FineTune = gsl::narrow_cast<int>(props.lFineTune)};

    return true;
}

template<>
void EaxPitchShifterCommitter::SetDefaults(EaxEffectProps &props)
{
    props = EAXPITCHSHIFTERPROPERTIES{
        .lCoarseTune = EAXPITCHSHIFTER_DEFAULTCOARSETUNE,
        .lFineTune = EAXPITCHSHIFTER_DEFAULTFINETUNE};
}

template<>
void EaxPitchShifterCommitter::Get(const EaxCall &call, const EAXPITCHSHIFTERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXPITCHSHIFTER_NONE: break;
    case EAXPITCHSHIFTER_ALLPARAMETERS: call.store(props); break;
    case EAXPITCHSHIFTER_COARSETUNE: call.store(props.lCoarseTune); break;
    case EAXPITCHSHIFTER_FINETUNE: call.store(props.lFineTune); break;
    default: fail_unknown_property_id();
    }
}

template<>
void EaxPitchShifterCommitter::Set(const EaxCall &call, EAXPITCHSHIFTERPROPERTIES &props)
{
    switch(call.get_property_id())
    {
    case EAXPITCHSHIFTER_NONE: break;
    case EAXPITCHSHIFTER_ALLPARAMETERS: defer<AllValidator>(call, props); break;
    case EAXPITCHSHIFTER_COARSETUNE: defer<CoarseTuneValidator>(call, props.lCoarseTune); break;
    case EAXPITCHSHIFTER_FINETUNE: defer<FineTuneValidator>(call, props.lFineTune); break;
    default: fail_unknown_property_id();
    }
}

#endif // ALSOFT_EAX
