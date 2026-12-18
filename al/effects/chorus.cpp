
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
import core.logging;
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
#include "core/logging.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "opthelpers.hpp"
#endif


namespace {

static_assert(ChorusMaxDelay >= AL_CHORUS_MAX_DELAY, "Chorus max delay too small");
static_assert(FlangerMaxDelay >= AL_FLANGER_MAX_DELAY, "Flanger max delay too small");

static_assert(AL_CHORUS_WAVEFORM_SINUSOID == AL_FLANGER_WAVEFORM_SINUSOID, "Chorus/Flanger waveform value mismatch");
static_assert(AL_CHORUS_WAVEFORM_TRIANGLE == AL_FLANGER_WAVEFORM_TRIANGLE, "Chorus/Flanger waveform value mismatch");

enum class ChorusParamI : ALenum {
    Waveform = AL_CHORUS_WAVEFORM,
    Phase = AL_CHORUS_PHASE,
};
enum class ChorusParamF : ALenum {
    Rate = AL_CHORUS_RATE,
    Depth = AL_CHORUS_DEPTH,
    Feedback = AL_CHORUS_FEEDBACK,
    Delay = AL_CHORUS_DELAY,
};

enum class FlangerParamI : ALenum {
    Waveform = AL_FLANGER_WAVEFORM,
    Phase = AL_FLANGER_PHASE,
};
enum class FlangerParamF : ALenum {
    Rate = AL_FLANGER_RATE,
    Depth = AL_FLANGER_DEPTH,
    Feedback = AL_FLANGER_FEEDBACK,
    Delay = AL_FLANGER_DELAY,
};

[[nodiscard]] constexpr
auto NumValsFromProp(ChorusParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case ChorusParamI::Waveform:
    case ChorusParamI::Phase:
        return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(ChorusParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case ChorusParamF::Rate:
    case ChorusParamF::Depth:
    case ChorusParamF::Delay:
    case ChorusParamF::Feedback:
        return 1;
    }
    return 0;
}

[[nodiscard]] constexpr
auto NumValsFromProp(FlangerParamI const param) noexcept -> unsigned
{
    switch(param)
    {
    case FlangerParamI::Waveform:
    case FlangerParamI::Phase:
        return 1;
    }
    return 0;
}
[[nodiscard]] constexpr
auto NumValsFromProp(FlangerParamF const param) noexcept -> unsigned
{
    switch(param)
    {
    case FlangerParamF::Rate:
    case FlangerParamF::Depth:
    case FlangerParamF::Delay:
    case FlangerParamF::Feedback:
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


[[nodiscard]] constexpr
auto WaveformFromEnum(ALenum const type) noexcept -> std::optional<ChorusWaveform>
{
    switch(type)
    {
    case AL_CHORUS_WAVEFORM_SINUSOID: return ChorusWaveform::Sinusoid;
    case AL_CHORUS_WAVEFORM_TRIANGLE: return ChorusWaveform::Triangle;
    default: return std::nullopt;
    }
}
[[nodiscard]] constexpr
auto EnumFromWaveform(ChorusWaveform const type) -> ALenum
{
    switch(type)
    {
    case ChorusWaveform::Sinusoid: return AL_CHORUS_WAVEFORM_SINUSOID;
    case ChorusWaveform::Triangle: return AL_CHORUS_WAVEFORM_TRIANGLE;
    }
    throw std::runtime_error{al::format("Invalid chorus waveform: {}",
        int{al::to_underlying(type)})};
}

} // namespace

void ChorusEffectHandler::SetParam(al::Context& context, ChorusProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ChorusParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ChorusParamI{param})
    {
    case ChorusParamI::Waveform:
        CheckSize(1);
        if(auto const formopt = WaveformFromEnum(values[0]))
            props.Waveform = *formopt;
        else
            context.throw_error(AL_INVALID_VALUE, "Invalid chorus waveform: {:#04x}",
                as_unsigned(values[0]));
        return;

    case ChorusParamI::Phase:
        CheckSize(1);
        if(!(values[0] >= AL_CHORUS_MIN_PHASE and values[0] <= AL_CHORUS_MAX_PHASE))
            context.throw_error(AL_INVALID_VALUE, "Chorus phase out of range: {}", values[0]);
        props.Phase = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid chorus integer property {:#04x}",
        as_unsigned(param));
}
void ChorusEffectHandler::SetParam(al::Context& context, ChorusProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ChorusParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ChorusParamF{param})
    {
    case ChorusParamF::Rate:
        CheckSize(1);
        if(!(values[0] >= AL_CHORUS_MIN_RATE and values[0] <= AL_CHORUS_MAX_RATE))
            context.throw_error(AL_INVALID_VALUE, "Chorus rate out of range: {}", values[0]);
        props.Rate = values[0];
        return;

    case ChorusParamF::Depth:
        CheckSize(1);
        if(!(values[0] >= AL_CHORUS_MIN_DEPTH and values[0] <= AL_CHORUS_MAX_DEPTH))
            context.throw_error(AL_INVALID_VALUE, "Chorus depth out of range: {}", values[0]);
        props.Depth = values[0];
        return;

    case ChorusParamF::Feedback:
        CheckSize(1);
        if(!(values[0] >= AL_CHORUS_MIN_FEEDBACK and values[0] <= AL_CHORUS_MAX_FEEDBACK))
            context.throw_error(AL_INVALID_VALUE, "Chorus feedback out of range: {}", values[0]);
        props.Feedback = values[0];
        return;

    case ChorusParamF::Delay:
        CheckSize(1);
        if(!(values[0] >= AL_CHORUS_MIN_DELAY and values[0] <= AL_CHORUS_MAX_DELAY))
            context.throw_error(AL_INVALID_VALUE, "Chorus delay out of range: {}", values[0]);
        props.Delay = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid chorus float property {:#04x}",
        as_unsigned(param));
}

void ChorusEffectHandler::GetParam(al::Context& context, ChorusProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ChorusParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ChorusParamI{param})
    {
    case ChorusParamI::Waveform:
        CheckSize(1);
        values[0] = EnumFromWaveform(props.Waveform);
        return;
    case ChorusParamI::Phase: CheckSize(1); values[0] = props.Phase; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid chorus integer property {:#04x}",
        as_unsigned(param));
}
void ChorusEffectHandler::GetParam(al::Context& context, ChorusProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, ChorusParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(ChorusParamF{param})
    {
    case ChorusParamF::Rate: CheckSize(1); values[0] = props.Rate; return;
    case ChorusParamF::Depth: CheckSize(1); values[0] = props.Depth; return;
    case ChorusParamF::Feedback: CheckSize(1); values[0] = props.Feedback; return;
    case ChorusParamF::Delay: CheckSize(1); values[0] = props.Delay; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid chorus float property {:#04x}",
        as_unsigned(param));
}


void FlangerEffectHandler::SetParam(al::Context& context, ChorusProps& props,
    ALenum const param, int const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FlangerParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FlangerParamI{param})
    {
    case FlangerParamI::Waveform:
        CheckSize(1);
        if(auto const formopt = WaveformFromEnum(values[0]))
            props.Waveform = *formopt;
        else
            context.throw_error(AL_INVALID_VALUE, "Invalid flanger waveform: {:#04x}",
                as_unsigned(values[0]));
        return;

    case FlangerParamI::Phase:
        CheckSize(1);
        if(!(values[0] >= AL_FLANGER_MIN_PHASE and values[0] <= AL_FLANGER_MAX_PHASE))
            context.throw_error(AL_INVALID_VALUE, "Flanger phase out of range: {}", values[0]);
        props.Phase = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid flanger integer property {:#04x}",
        as_unsigned(param));
}
void FlangerEffectHandler::SetParam(al::Context& context, ChorusProps& props,
    ALenum const param, float const*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FlangerParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FlangerParamF{param})
    {
    case FlangerParamF::Rate:
        CheckSize(1);
        if(!(values[0] >= AL_FLANGER_MIN_RATE and values[0] <= AL_FLANGER_MAX_RATE))
            context.throw_error(AL_INVALID_VALUE, "Flanger rate out of range: {}", values[0]);
        props.Rate = values[0];
        return;

    case FlangerParamF::Depth:
        CheckSize(1);
        if(!(values[0] >= AL_FLANGER_MIN_DEPTH and values[0] <= AL_FLANGER_MAX_DEPTH))
            context.throw_error(AL_INVALID_VALUE, "Flanger depth out of range: {}", values[0]);
        props.Depth = values[0];
        return;

    case FlangerParamF::Feedback:
        CheckSize(1);
        if(!(values[0] >= AL_FLANGER_MIN_FEEDBACK and values[0] <= AL_FLANGER_MAX_FEEDBACK))
            context.throw_error(AL_INVALID_VALUE, "Flanger feedback out of range: {}", values[0]);
        props.Feedback = values[0];
        return;

    case FlangerParamF::Delay:
        CheckSize(1);
        if(!(values[0] >= AL_FLANGER_MIN_DELAY and values[0] <= AL_FLANGER_MAX_DELAY))
            context.throw_error(AL_INVALID_VALUE, "Flanger delay out of range: {}", values[0]);
        props.Delay = values[0];
        return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid flanger float property {:#04x}",
        as_unsigned(param));
}

void FlangerEffectHandler::GetParam(al::Context& context, ChorusProps const& props,
    ALenum const param, int*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FlangerParamI{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FlangerParamI{param})
    {
    case FlangerParamI::Waveform:
        CheckSize(1);
        values[0] = EnumFromWaveform(props.Waveform);
        return;
    case FlangerParamI::Phase: CheckSize(1); values[0] = props.Phase; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid flanger integer property {:#04x}",
        as_unsigned(param));
}
void FlangerEffectHandler::GetParam(al::Context& context, ChorusProps const& props,
    ALenum const param, float*const vals, std::optional<std::size_t> const count)
{
    auto const values = span_from(vals, count, FlangerParamF{param});
    auto CheckSize = GetSizeChecker(context, param, values);
    switch(FlangerParamF{param})
    {
    case FlangerParamF::Rate: CheckSize(1); values[0] = props.Rate; return;
    case FlangerParamF::Depth: CheckSize(1); values[0] = props.Depth; return;
    case FlangerParamF::Feedback: CheckSize(1); values[0] = props.Feedback; return;
    case FlangerParamF::Delay: CheckSize(1); values[0] = props.Delay; return;
    }

    context.throw_error(AL_INVALID_ENUM, "Invalid flanger float property {:#04x}",
        as_unsigned(param));
}


#if ALSOFT_EAX
namespace {

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxChorusException final : EaxException {
    explicit EaxChorusException(std::string_view const message)
        : EaxException{"EAX_CHORUS_EFFECT", message}
    { }
};

/* NOLINTNEXTLINE(clazy-copyable-polymorphic) Exceptions must be copyable. */
struct EaxFlangerException final : EaxException {
    explicit EaxFlangerException(std::string_view const message)
        : EaxException{"EAX_FLANGER_EFFECT",message}
    { }
};

struct EaxChorusTraits {
    using EaxProps = EAXCHORUSPROPERTIES;
    using Committer = EaxChorusCommitter;
    using Exception = EaxChorusException;

    static constexpr auto eax_none_param_id() { return EAXCHORUS_NONE; }
    static constexpr auto eax_allparameters_param_id() { return EAXCHORUS_ALLPARAMETERS; }
    static constexpr auto eax_waveform_param_id() { return EAXCHORUS_WAVEFORM; }
    static constexpr auto eax_phase_param_id() { return EAXCHORUS_PHASE; }
    static constexpr auto eax_rate_param_id() { return EAXCHORUS_RATE; }
    static constexpr auto eax_depth_param_id() { return EAXCHORUS_DEPTH; }
    static constexpr auto eax_feedback_param_id() { return EAXCHORUS_FEEDBACK; }
    static constexpr auto eax_delay_param_id() { return EAXCHORUS_DELAY; }

    static constexpr auto eax_min_waveform() { return EAXCHORUS_MINWAVEFORM; }
    static constexpr auto eax_min_phase() { return EAXCHORUS_MINPHASE; }
    static constexpr auto eax_min_rate() { return EAXCHORUS_MINRATE; }
    static constexpr auto eax_min_depth() { return EAXCHORUS_MINDEPTH; }
    static constexpr auto eax_min_feedback() { return EAXCHORUS_MINFEEDBACK; }
    static constexpr auto eax_min_delay() { return EAXCHORUS_MINDELAY; }

    static constexpr auto eax_max_waveform() { return EAXCHORUS_MAXWAVEFORM; }
    static constexpr auto eax_max_phase() { return EAXCHORUS_MAXPHASE; }
    static constexpr auto eax_max_rate() { return EAXCHORUS_MAXRATE; }
    static constexpr auto eax_max_depth() { return EAXCHORUS_MAXDEPTH; }
    static constexpr auto eax_max_feedback() { return EAXCHORUS_MAXFEEDBACK; }
    static constexpr auto eax_max_delay() { return EAXCHORUS_MAXDELAY; }

    static constexpr auto eax_default_waveform() { return EAXCHORUS_DEFAULTWAVEFORM; }
    static constexpr auto eax_default_phase() { return EAXCHORUS_DEFAULTPHASE; }
    static constexpr auto eax_default_rate() { return EAXCHORUS_DEFAULTRATE; }
    static constexpr auto eax_default_depth() { return EAXCHORUS_DEFAULTDEPTH; }
    static constexpr auto eax_default_feedback() { return EAXCHORUS_DEFAULTFEEDBACK; }
    static constexpr auto eax_default_delay() { return EAXCHORUS_DEFAULTDELAY; }

    static constexpr auto eax_waveform(eax_ulong const type) -> ChorusWaveform
    {
        if(type == EAX_CHORUS_SINUSOID) return ChorusWaveform::Sinusoid;
        if(type == EAX_CHORUS_TRIANGLE) return ChorusWaveform::Triangle;
        return ChorusWaveform::Sinusoid;
    }
}; // EaxChorusTraits

struct EaxFlangerTraits {
    using EaxProps = EAXFLANGERPROPERTIES;
    using Committer = EaxFlangerCommitter;
    using Exception = EaxFlangerException;

    static constexpr auto eax_none_param_id() { return EAXFLANGER_NONE; }
    static constexpr auto eax_allparameters_param_id() { return EAXFLANGER_ALLPARAMETERS; }
    static constexpr auto eax_waveform_param_id() { return EAXFLANGER_WAVEFORM; }
    static constexpr auto eax_phase_param_id() { return EAXFLANGER_PHASE; }
    static constexpr auto eax_rate_param_id() { return EAXFLANGER_RATE; }
    static constexpr auto eax_depth_param_id() { return EAXFLANGER_DEPTH; }
    static constexpr auto eax_feedback_param_id() { return EAXFLANGER_FEEDBACK; }
    static constexpr auto eax_delay_param_id() { return EAXFLANGER_DELAY; }

    static constexpr auto eax_min_waveform() { return EAXFLANGER_MINWAVEFORM; }
    static constexpr auto eax_min_phase() { return EAXFLANGER_MINPHASE; }
    static constexpr auto eax_min_rate() { return EAXFLANGER_MINRATE; }
    static constexpr auto eax_min_depth() { return EAXFLANGER_MINDEPTH; }
    static constexpr auto eax_min_feedback() { return EAXFLANGER_MINFEEDBACK; }
    static constexpr auto eax_min_delay() { return EAXFLANGER_MINDELAY; }

    static constexpr auto eax_max_waveform() { return EAXFLANGER_MAXWAVEFORM; }
    static constexpr auto eax_max_phase() { return EAXFLANGER_MAXPHASE; }
    static constexpr auto eax_max_rate() { return EAXFLANGER_MAXRATE; }
    static constexpr auto eax_max_depth() { return EAXFLANGER_MAXDEPTH; }
    static constexpr auto eax_max_feedback() { return EAXFLANGER_MAXFEEDBACK; }
    static constexpr auto eax_max_delay() { return EAXFLANGER_MAXDELAY; }

    static constexpr auto eax_default_waveform() { return EAXFLANGER_DEFAULTWAVEFORM; }
    static constexpr auto eax_default_phase() { return EAXFLANGER_DEFAULTPHASE; }
    static constexpr auto eax_default_rate() { return EAXFLANGER_DEFAULTRATE; }
    static constexpr auto eax_default_depth() { return EAXFLANGER_DEFAULTDEPTH; }
    static constexpr auto eax_default_feedback() { return EAXFLANGER_DEFAULTFEEDBACK; }
    static constexpr auto eax_default_delay() { return EAXFLANGER_DEFAULTDELAY; }

    static constexpr auto eax_waveform(eax_ulong const type) -> ChorusWaveform
    {
        if(type == EAX_FLANGER_SINUSOID) return ChorusWaveform::Sinusoid;
        if(type == EAX_FLANGER_TRIANGLE) return ChorusWaveform::Triangle;
        return ChorusWaveform::Sinusoid;
    }
}; // EaxFlangerTraits


template<typename TTraits>
struct ChorusFlangerEffect {
    using Traits = TTraits;
    using EaxProps = Traits::EaxProps;
    using Committer = Traits::Committer;
    using Exception = Traits::Exception;

    struct WaveformValidator {
        void operator()(eax_ulong const ulWaveform) const
        {
            eax_validate_range<Exception>(
                "Waveform",
                ulWaveform,
                Traits::eax_min_waveform(),
                Traits::eax_max_waveform());
        }
    }; // WaveformValidator

    struct PhaseValidator {
        void operator()(eax_long const lPhase) const
        {
            eax_validate_range<Exception>(
                "Phase",
                lPhase,
                Traits::eax_min_phase(),
                Traits::eax_max_phase());
        }
    }; // PhaseValidator

    struct RateValidator {
        void operator()(float const flRate) const
        {
            eax_validate_range<Exception>(
                "Rate",
                flRate,
                Traits::eax_min_rate(),
                Traits::eax_max_rate());
        }
    }; // RateValidator

    struct DepthValidator {
        void operator()(float const flDepth) const
        {
            eax_validate_range<Exception>(
                "Depth",
                flDepth,
                Traits::eax_min_depth(),
                Traits::eax_max_depth());
        }
    }; // DepthValidator

    struct FeedbackValidator {
        void operator()(float const flFeedback) const
        {
            eax_validate_range<Exception>(
                "Feedback",
                flFeedback,
                Traits::eax_min_feedback(),
                Traits::eax_max_feedback());
        }
    }; // FeedbackValidator

    struct DelayValidator {
        void operator()(float const flDelay) const
        {
            eax_validate_range<Exception>(
                "Delay",
                flDelay,
                Traits::eax_min_delay(),
                Traits::eax_max_delay());
        }
    }; // DelayValidator

    struct AllValidator {
        void operator()(const EaxProps& all) const
        {
            WaveformValidator{}(all.ulWaveform);
            PhaseValidator{}(all.lPhase);
            RateValidator{}(all.flRate);
            DepthValidator{}(all.flDepth);
            FeedbackValidator{}(all.flFeedback);
            DelayValidator{}(all.flDelay);
        }
    }; // AllValidator

    static void SetDefaults(EaxEffectProps &props)
    {
        props = EaxProps{
            .ulWaveform = Traits::eax_default_waveform(),
            .lPhase = Traits::eax_default_phase(),
            .flRate = Traits::eax_default_rate(),
            .flDepth = Traits::eax_default_depth(),
            .flFeedback = Traits::eax_default_feedback(),
            .flDelay = Traits::eax_default_delay()};
    }


    static void Get(const EaxCall &call, const EaxProps &all)
    {
        switch(call.get_property_id())
        {
        case Traits::eax_none_param_id(): break;
        case Traits::eax_allparameters_param_id(): call.store(all); break;
        case Traits::eax_waveform_param_id(): call.store(all.ulWaveform); break;
        case Traits::eax_phase_param_id(): call.store(all.lPhase); break;
        case Traits::eax_rate_param_id(): call.store(all.flRate); break;
        case Traits::eax_depth_param_id(): call.store(all.flDepth); break;
        case Traits::eax_feedback_param_id(): call.store(all.flFeedback); break;
        case Traits::eax_delay_param_id(): call.store(all.flDelay); break;
        default: Committer::fail_unknown_property_id();
        }
    }

    static void Set(const EaxCall &call, EaxProps &all)
    {
        switch(call.get_property_id())
        {
        case Traits::eax_none_param_id():
            break;
        case Traits::eax_allparameters_param_id():
            Committer::template defer<AllValidator>(call, all);
            break;
        case Traits::eax_waveform_param_id():
            Committer::template defer<WaveformValidator>(call, all.ulWaveform);
            break;
        case Traits::eax_phase_param_id():
            Committer::template defer<PhaseValidator>(call, all.lPhase);
            break;
        case Traits::eax_rate_param_id():
            Committer::template defer<RateValidator>(call, all.flRate);
            break;
        case Traits::eax_depth_param_id():
            Committer::template defer<DepthValidator>(call, all.flDepth);
            break;
        case Traits::eax_feedback_param_id():
            Committer::template defer<FeedbackValidator>(call, all.flFeedback);
            break;
        case Traits::eax_delay_param_id():
            Committer::template defer<DelayValidator>(call, all.flDelay);
            break;
        default:
            Committer::fail_unknown_property_id();
        }
    }

    static bool Commit(const EaxProps &props, EaxEffectProps &props_, ChorusProps &al_props_)
    {
        if(auto *cur = std::get_if<EaxProps>(&props_); cur && *cur == props)
            return false;

        props_ = props;

        al_props_.Waveform = Traits::eax_waveform(props.ulWaveform);
        al_props_.Phase = gsl::narrow_cast<int>(props.lPhase);
        al_props_.Rate = props.flRate;
        al_props_.Depth = props.flDepth;
        al_props_.Feedback = props.flFeedback;
        al_props_.Delay = props.flDelay;
        if(EaxTraceCommits) [[unlikely]]
        {
            TRACE("Chorus/flanger commit:\n"
                "  Waveform: {}\n"
                "  Phase: {}\n"
                "  Rate: {:f}\n"
                "  Depth: {:f}\n"
                "  Feedback: {:f}\n"
                "  Delay: {:f}", al::to_underlying(al_props_.Waveform), al_props_.Phase,
                al_props_.Rate, al_props_.Depth, al_props_.Feedback, al_props_.Delay);
        }

        return true;
    }
}; // EaxChorusFlangerEffect

} // namespace

template<> [[noreturn]]
void EaxChorusCommitter::fail(std::string_view const message)
{ throw EaxChorusException{message}; }

template<>
auto EaxChorusCommitter::commit(const EAXCHORUSPROPERTIES &props) const -> bool
{
    using Committer = ChorusFlangerEffect<EaxChorusTraits>;
    return Committer::Commit(props, mEaxProps, mAlProps.emplace<ChorusProps>());
}

template<>
void EaxChorusCommitter::SetDefaults(EaxEffectProps &props)
{
    using Committer = ChorusFlangerEffect<EaxChorusTraits>;
    Committer::SetDefaults(props);
}

template<>
void EaxChorusCommitter::Get(const EaxCall &call, const EAXCHORUSPROPERTIES &props)
{
    using Committer = ChorusFlangerEffect<EaxChorusTraits>;
    Committer::Get(call, props);
}

template<>
void EaxChorusCommitter::Set(const EaxCall &call, EAXCHORUSPROPERTIES &props)
{
    using Committer = ChorusFlangerEffect<EaxChorusTraits>;
    Committer::Set(call, props);
}


template<> [[noreturn]]
void EaxFlangerCommitter::fail(std::string_view const message)
{ throw EaxFlangerException{message}; }

template<>
auto EaxFlangerCommitter::commit(const EAXFLANGERPROPERTIES &props) const -> bool
{
    using Committer = ChorusFlangerEffect<EaxFlangerTraits>;
    return Committer::Commit(props, mEaxProps, mAlProps.emplace<ChorusProps>());
}

template<>
void EaxFlangerCommitter::SetDefaults(EaxEffectProps &props)
{
    using Committer = ChorusFlangerEffect<EaxFlangerTraits>;
    Committer::SetDefaults(props);
}

template<>
void EaxFlangerCommitter::Get(const EaxCall &call, const EAXFLANGERPROPERTIES &props)
{
    using Committer = ChorusFlangerEffect<EaxFlangerTraits>;
    Committer::Get(call, props);
}

template<>
void EaxFlangerCommitter::Set(const EaxCall &call, EAXFLANGERPROPERTIES &props)
{
    using Committer = ChorusFlangerEffect<EaxFlangerTraits>;
    Committer::Set(call, props);
}

#endif // ALSOFT_EAX
