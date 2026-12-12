
#include "config.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <csignal>

#if HAVE_CXXMODULES
import common.std;
import openal;

import al.iface;
import alc.device;
import backends.base;
import core.devformat;
import core.hrtf;
import core.logging;
import core.mastering;
import gsl;
import intrusive_ptr;
import numeric;
import zudl;

#else

#include <algorithm>
#include <bit>
#include <variant>

#include "AL/alc.h"

#include "al/buffer.h"
#include "al/effect.h"
#include "al/filter.h"
#include "alc/backends/base.hpp"
#include "alc/device.h"
#include "core/devformat.hpp"
#include "core/hrtf.hpp"
#include "core/logging.h"
#include "core/mastering.hpp"
#include "gsl/gsl"
#include "intrusive_ptr.hpp"
#include "numeric.hpp"
#include "zudl.hpp"
#endif


namespace {

using voidp = void*;

} // namespace

namespace al {

void DeviceDeleter::operator()(gsl::owner<Device*> device) const noexcept
{ delete device; }

auto Device::Create(DeviceType type) -> intrusive_ptr<Device>
{ return intrusive_ptr{new Device{type}}; }

Device::Device(DeviceType type) : DeviceBase{type}
{ }

Device::~Device()
{
    TRACE("Freeing device {}", voidp{this});

    Backend = nullptr;

    using ssize_t = std::make_signed_t<std::size_t>;
    auto count = std::accumulate(BufferList.cbegin(), BufferList.cend(), 0_z,
        [](ssize_t const cur, BufferSubList const& sublist) noexcept -> ssize_t
        { return cur + std::popcount(~sublist.mFreeMask); });
    if(count > 0)
        WARN("{} Buffer{} not deleted", count, (count==1)?"":"s");

    count = std::accumulate(EffectList.cbegin(), EffectList.cend(), 0_z,
        [](ssize_t const cur, EffectSubList const& sublist) noexcept -> ssize_t
        { return cur + std::popcount(~sublist.mFreeMask); });
    if(count > 0)
        WARN("{} Effect{} not deleted", count, (count==1)?"":"s");

    count = std::accumulate(FilterList.cbegin(), FilterList.cend(), 0_z,
        [](ssize_t const cur, FilterSubList const& sublist) noexcept -> ssize_t
        { return cur + std::popcount(~sublist.mFreeMask); });
    if(count > 0)
        WARN("{} Filter{} not deleted", count, (count==1)?"":"s");
}

void Device::enumerateHrtfs()
{
    mHrtfList = EnumerateHrtf(configValue<std::string>({}, "hrtf-paths"));
    if(auto defhrtfopt = configValue<std::string>({}, "default-hrtf"))
    {
        if(const auto iter = std::ranges::find(mHrtfList, *defhrtfopt); iter == mHrtfList.end())
            WARN("Failed to find default HRTF \"{}\"", *defhrtfopt);
        else if(iter != mHrtfList.begin())
            std::rotate(mHrtfList.begin(), iter, iter+1);
    }
}

auto Device::getOutputMode1() const noexcept -> OutputMode1
{
    if(mContexts.load(std::memory_order_relaxed)->empty())
        return OutputMode1::Any;

    switch(FmtChans)
    {
    case DevFmtChannels::Mono: return OutputMode1::Mono;
    case DevFmtChannels::Stereo:
        if(std::holds_alternative<HrtfPostProcess>(mPostProcess))
            return OutputMode1::Hrtf;
        if(std::holds_alternative<UhjPostProcess>(mPostProcess))
            return OutputMode1::Uhj2;
        return OutputMode1::StereoBasic;
    case DevFmtChannels::Quad: return OutputMode1::Quad;
    case DevFmtChannels::X51: return OutputMode1::X51;
    case DevFmtChannels::X61: return OutputMode1::X61;
    case DevFmtChannels::X71: return OutputMode1::X71;
    case DevFmtChannels::X714:
    case DevFmtChannels::X7144:
    case DevFmtChannels::X3D71:
    case DevFmtChannels::Ambi3D:
        break;
    }
    return OutputMode1::Any;
}


void Device::SetError(Device *device, ALCenum errorCode)
{
    WARN("Error generated on device {}, code {:#04x}", voidp{device}, as_unsigned(errorCode));
    if(sTrapALCError)
    {
#ifdef _WIN32
        /* DebugBreak() will cause an exception if there is no debugger */
        if(IsDebuggerPresent())
            DebugBreak();
#elif defined(SIGTRAP)
        std::raise(SIGTRAP);
#endif
    }

    if(device)
        device->mLastError.store(errorCode);
    else
        sLastGlobalError.store(errorCode);
}

} // namespace al
