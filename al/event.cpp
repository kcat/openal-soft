
#include "config.h"

#include "direct_defs.h"

#if HAVE_CXXMODULES
import common.std;
import openal;
#include "openal_apientry.h"

import al.iface;
import alc.context;
import atomic;
import core.async_event;
import core.effects.base;
import core.except;
import core.logging;
import format;
import gsl;
import intrusive_ptr;
import numeric;

#else

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <variant>

#include "AL/al.h"
#include "AL/alext.h"

#include "al/event.h"
#include "alc/context.hpp"
#include "alformat.hpp"
#include "atomic.hpp"
#include "core/async_event.hpp"
#include "core/effects/base.hpp"
#include "core/except.hpp"
#include "core/logging.h"
#include "gsl/gsl"
#include "intrusive_ptr.hpp"
#include "numeric.hpp"
#endif


namespace {

using namespace std::string_view_literals;

template<typename... Ts>
struct overloaded : Ts... { using Ts::operator()...; };

template<class... Ts>
overloaded(Ts...) -> overloaded<Ts...>;

auto EventThread(gsl::not_null<al::Context*> const context) -> void
{
    auto const ring = gsl::not_null{context->mAsyncEvents.get()};
    auto quitnow = false;
    while(!quitnow)
    {
        auto const evt_span = ring->getReadVector()[0];
        if(evt_span.empty())
        {
            al::atomic_wait(context->mEventsPending, std::uint32_t{0}, std::memory_order_acquire);
            context->mEventsPending.store(0, std::memory_order_release);
            continue;
        }

        auto eventlock = std::lock_guard{context->mEventCbLock};
        const auto enabledevts = context->mEnabledEvts.load(std::memory_order_acquire);
        for(auto &event : evt_span)
        {
            quitnow = std::holds_alternative<AsyncKillThread>(event);
            if(quitnow) [[unlikely]] break;

            std::visit(overloaded {
                [](AsyncKillThread&) { },
                [](AsyncEffectReleaseEvent const &evt)
                {
                    al::intrusive_ptr{evt.mEffectState};
                },
                [context,enabledevts](AsyncSourceStateEvent const &evt)
                {
                    if(!context->mEventCb || !enabledevts.test(AsyncEnableBits::SourceState))
                        return;

                    auto state = ALuint{};
                    auto state_sv = std::string_view{};
                    switch(evt.mState)
                    {
                    case AsyncSrcState::Reset:
                        state_sv = "AL_INITIAL"sv;
                        state = AL_INITIAL;
                        break;
                    case AsyncSrcState::Stop:
                        state_sv = "AL_STOPPED"sv;
                        state = AL_STOPPED;
                        break;
                    case AsyncSrcState::Play:
                        state_sv = "AL_PLAYING"sv;
                        state = AL_PLAYING;
                        break;
                    case AsyncSrcState::Pause:
                        state_sv = "AL_PAUSED"sv;
                        state = AL_PAUSED;
                        break;
                    }

                    const auto msg = al::format("Source ID {} state has changed to {}", evt.mId,
                        state_sv);
                    context->mEventCb(AL_EVENT_TYPE_SOURCE_STATE_CHANGED_SOFT, evt.mId, state,
                        al::saturating_cast<ALsizei>(msg.size()), msg.c_str(),
                        context->mEventParam);
                },
                [context,enabledevts](AsyncBufferCompleteEvent const &evt)
                {
                    if(!context->mEventCb || !enabledevts.test(AsyncEnableBits::BufferCompleted))
                        return;

                    const auto msg = al::format("{} buffer{} completed", evt.mCount,
                        (evt.mCount == 1) ? "" : "s");
                    context->mEventCb(AL_EVENT_TYPE_BUFFER_COMPLETED_SOFT, evt.mId, evt.mCount,
                        al::saturating_cast<ALsizei>(msg.size()), msg.c_str(),
                        context->mEventParam);
                },
                [context,enabledevts](AsyncDisconnectEvent const &evt)
                {
                    if(!context->mEventCb || !enabledevts.test(AsyncEnableBits::Disconnected))
                        return;

                    context->mEventCb(AL_EVENT_TYPE_DISCONNECTED_SOFT, 0, 0,
                        al::saturating_cast<ALsizei>(evt.msg.size()), evt.msg.c_str(),
                        context->mEventParam);
                }
            }, event);
        }
        ring->readAdvance(evt_span.size());
    }
}

[[nodiscard]]
constexpr auto GetEventType(ALenum const etype) noexcept -> std::optional<AsyncEnableBits>
{
    switch(etype)
    {
    case AL_EVENT_TYPE_BUFFER_COMPLETED_SOFT: return AsyncEnableBits::BufferCompleted;
    case AL_EVENT_TYPE_DISCONNECTED_SOFT: return AsyncEnableBits::Disconnected;
    case AL_EVENT_TYPE_SOURCE_STATE_CHANGED_SOFT: return AsyncEnableBits::SourceState;
    }
    return std::nullopt;
}


void alEventControlSOFT_(al::Context& context, ALsizei const count, ALenum const *const types,
    ALboolean const enable) noexcept
try {
    if(count < 0)
        context.throw_error(AL_INVALID_VALUE, "Controlling {} events", count);
    if(count <= 0) [[unlikely]] return;

    if(!types)
        context.throw_error(AL_INVALID_VALUE, "NULL pointer");

    auto flags = ContextBase::AsyncEventBitset{};
    std::ranges::for_each(std::views::counted(types, count), [&context,&flags](ALenum const evttype)
    {
        auto const etype = GetEventType(evttype);
        if(!etype)
            context.throw_error(AL_INVALID_ENUM, "Invalid event type {:#04x}",
                as_unsigned(evttype));
        flags.set(*etype);
    });

    if(enable)
    {
        auto enabledevts = context.mEnabledEvts.load(std::memory_order_relaxed);
        while(context.mEnabledEvts.compare_exchange_weak(enabledevts, enabledevts|flags,
            std::memory_order_acq_rel, std::memory_order_acquire) == 0)
        {
            /* enabledevts is (re-)filled with the current value on failure, so
             * just try again.
             */
        }
    }
    else
    {
        auto enabledevts = context.mEnabledEvts.load(std::memory_order_relaxed);
        while(context.mEnabledEvts.compare_exchange_weak(enabledevts, enabledevts&~flags,
            std::memory_order_acq_rel, std::memory_order_acquire) == 0)
        {
        }
        /* Wait to ensure the event handler sees the changed flags before
         * returning.
         */
        std::ignore = std::lock_guard{context.mEventCbLock};
    }
}
catch(al::base_exception&) {
}
catch(std::exception &e) {
    ERR("Caught exception: {}", e.what());
}

void alEventCallbackSOFT_(al::Context& context, ALEVENTPROCSOFT const callback,
    void *const userParam) noexcept
try {
    auto const eventlock = std::lock_guard{context.mEventCbLock};
    context.mEventCb = callback;
    context.mEventParam = userParam;
}
catch(al::base_exception&) {
}
catch(std::exception &e) {
    ERR("Caught exception: {}", e.what());
}

} // namespace


void StartEventThrd(al::Context *ctx)
{
    try {
        ctx->mEventThread = std::thread{EventThread, ctx};
    }
    catch(std::exception& e) {
        ERR("Failed to start event thread: {}", e.what());
    }
    catch(...) {
        ERR("Failed to start event thread! Expect problems.");
    }
}

void StopEventThrd(al::Context *ctx)
{
    if(!ctx->mEventThread.joinable())
        return;

    auto const ring = gsl::not_null{ctx->mAsyncEvents.get()};
    auto evt_span = ring->getWriteVector()[0];
    if(evt_span.empty())
    {
        do {
            std::this_thread::yield();
            evt_span = ring->getWriteVector()[0];
        } while(evt_span.empty());
    }
    std::ignore = InitAsyncEvent<AsyncKillThread>(evt_span[0]);
    ring->writeAdvance(1);

    ctx->mEventsPending.store(1, std::memory_order_release);
    al::atomic_notify_all(ctx->mEventsPending);
    ctx->mEventThread.join();
}

DECL_FUNCEXT(AL_API, void, alEventControl,SOFT, ALsizei,count, const ALenum*,types, ALboolean,enable)
DECL_FUNCEXT(AL_API, void, alEventCallback,SOFT, ALEVENTPROCSOFT,callback, void*,userParam)
