
#include "config.h"

/* HACK: MSVC seems to crash here with modules. */
#if HAVE_CXXMODULES && !defined(_MSC_VER)
import common.std;

import backends.base;
import backends.exception;
import core.devformat;
import core.device;
import core.mixparams;
import format;

#else

#include <atomic>
#include <chrono>
#include <cstddef>
#include <span>
#include <utility>

#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alformat.hpp"
#include "core/devformat.hpp"
#include "core/device.h"
#include "core/mixparams.hpp"
#endif


namespace al {

auto backend_exception::make_string(al::string_view const fmt, al::format_args&& args)
    -> std::string
{ return al::vformat(fmt, std::move(args)); }

} // namespace al


auto BackendBase::reset() -> bool
{ throw al::backend_exception{al::backend_error::DeviceError, "Invalid BackendBase call"}; }

void BackendBase::captureSamples(std::span<std::byte> outbuffer [[maybe_unused]])
{ }

auto BackendBase::availableSamples() -> std::size_t
{ return 0; }

auto BackendBase::getClockLatency() -> ClockLatency
{
    auto ret = ClockLatency{};

    auto refcount = unsigned{};
    do {
        refcount = mDevice.waitForMix();
        ret.ClockTime = mDevice.getClockTime();
        std::atomic_thread_fence(std::memory_order_acquire);
    } while(refcount != mDevice.mMixCount.load(std::memory_order_relaxed));

    /* NOTE: The device will generally have about all but one periods filled at
     * any given time during playback. Without a more accurate measurement from
     * the output, this is an okay approximation.
     */
    ret.Latency = std::chrono::seconds{mDevice.mBufferSize - mDevice.mUpdateSize};
    ret.Latency /= mDevice.mSampleRate;

    return ret;
}

void BackendBase::setDefaultWFXChannelOrder() const
{
    mDevice.RealOut.ChannelIndex.fill(InvalidChannelIndex);

    switch(mDevice.FmtChans)
    {
    case DevFmtChannels::Mono:
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 0;
        break;
    case DevFmtChannels::Stereo:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)  = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight) = 1;
        break;
    case DevFmtChannels::Quad:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)  = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight) = 1;
        mDevice.RealOut.IndexFor(Channel::BackLeft)   = 2;
        mDevice.RealOut.IndexFor(Channel::BackRight)  = 3;
        break;
    case DevFmtChannels::X51:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 3;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 4;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 5;
        break;
    case DevFmtChannels::X61:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 3;
        mDevice.RealOut.IndexFor(Channel::BackCenter)  = 4;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 5;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 6;
        break;
    case DevFmtChannels::X71:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 3;
        mDevice.RealOut.IndexFor(Channel::BackLeft)    = 4;
        mDevice.RealOut.IndexFor(Channel::BackRight)   = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 7;
        break;
    case DevFmtChannels::X714:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)     = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)    = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter)   = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)           = 3;
        mDevice.RealOut.IndexFor(Channel::BackLeft)      = 4;
        mDevice.RealOut.IndexFor(Channel::BackRight)     = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)      = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)     = 7;
        mDevice.RealOut.IndexFor(Channel::TopFrontLeft)  = 8;
        mDevice.RealOut.IndexFor(Channel::TopFrontRight) = 9;
        mDevice.RealOut.IndexFor(Channel::TopBackLeft)   = 10;
        mDevice.RealOut.IndexFor(Channel::TopBackRight)  = 11;
        break;
    case DevFmtChannels::X7144:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)        = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)       = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter)      = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)              = 3;
        mDevice.RealOut.IndexFor(Channel::BackLeft)         = 4;
        mDevice.RealOut.IndexFor(Channel::BackRight)        = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)         = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)        = 7;
        mDevice.RealOut.IndexFor(Channel::TopFrontLeft)     = 8;
        mDevice.RealOut.IndexFor(Channel::TopFrontRight)    = 9;
        mDevice.RealOut.IndexFor(Channel::TopBackLeft)      = 10;
        mDevice.RealOut.IndexFor(Channel::TopBackRight)     = 11;
        mDevice.RealOut.IndexFor(Channel::BottomFrontLeft)  = 12;
        mDevice.RealOut.IndexFor(Channel::BottomFrontRight) = 13;
        mDevice.RealOut.IndexFor(Channel::BottomBackLeft)   = 14;
        mDevice.RealOut.IndexFor(Channel::BottomBackRight)  = 15;
        break;
    case DevFmtChannels::X3D71:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 2;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 3;
        mDevice.RealOut.IndexFor(Channel::Aux0)        = 4;
        mDevice.RealOut.IndexFor(Channel::Aux1)        = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 7;
        break;
    case DevFmtChannels::Ambi3D:
        break;
    }
}

void BackendBase::setDefaultChannelOrder() const
{
    mDevice.RealOut.ChannelIndex.fill(InvalidChannelIndex);

    switch(mDevice.FmtChans)
    {
    case DevFmtChannels::X51:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 2;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 3;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 4;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 5;
        return;
    case DevFmtChannels::X71:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::BackLeft)    = 2;
        mDevice.RealOut.IndexFor(Channel::BackRight)   = 3;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 4;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 7;
        return;
    case DevFmtChannels::X714:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)     = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)    = 1;
        mDevice.RealOut.IndexFor(Channel::BackLeft)      = 2;
        mDevice.RealOut.IndexFor(Channel::BackRight)     = 3;
        mDevice.RealOut.IndexFor(Channel::FrontCenter)   = 4;
        mDevice.RealOut.IndexFor(Channel::LFE)           = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)      = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)     = 7;
        mDevice.RealOut.IndexFor(Channel::TopFrontLeft)  = 8;
        mDevice.RealOut.IndexFor(Channel::TopFrontRight) = 9;
        mDevice.RealOut.IndexFor(Channel::TopBackLeft)   = 10;
        mDevice.RealOut.IndexFor(Channel::TopBackRight)  = 11;
        break;
    case DevFmtChannels::X7144:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)        = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)       = 1;
        mDevice.RealOut.IndexFor(Channel::BackLeft)         = 2;
        mDevice.RealOut.IndexFor(Channel::BackRight)        = 3;
        mDevice.RealOut.IndexFor(Channel::FrontCenter)      = 4;
        mDevice.RealOut.IndexFor(Channel::LFE)              = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)         = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)        = 7;
        mDevice.RealOut.IndexFor(Channel::TopFrontLeft)     = 8;
        mDevice.RealOut.IndexFor(Channel::TopFrontRight)    = 9;
        mDevice.RealOut.IndexFor(Channel::TopBackLeft)      = 10;
        mDevice.RealOut.IndexFor(Channel::TopBackRight)     = 11;
        mDevice.RealOut.IndexFor(Channel::BottomFrontLeft)  = 12;
        mDevice.RealOut.IndexFor(Channel::BottomFrontRight) = 13;
        mDevice.RealOut.IndexFor(Channel::BottomBackLeft)   = 14;
        mDevice.RealOut.IndexFor(Channel::BottomBackRight)  = 15;
        break;
    case DevFmtChannels::X3D71:
        mDevice.RealOut.IndexFor(Channel::FrontLeft)   = 0;
        mDevice.RealOut.IndexFor(Channel::FrontRight)  = 1;
        mDevice.RealOut.IndexFor(Channel::Aux0)        = 2;
        mDevice.RealOut.IndexFor(Channel::Aux1)        = 3;
        mDevice.RealOut.IndexFor(Channel::FrontCenter) = 4;
        mDevice.RealOut.IndexFor(Channel::LFE)         = 5;
        mDevice.RealOut.IndexFor(Channel::SideLeft)    = 6;
        mDevice.RealOut.IndexFor(Channel::SideRight)   = 7;
        return;

    /* Same as WFX order */
    case DevFmtChannels::Mono:
    case DevFmtChannels::Stereo:
    case DevFmtChannels::Quad:
    case DevFmtChannels::X61:
    case DevFmtChannels::Ambi3D:
        setDefaultWFXChannelOrder();
        break;
    }
}
