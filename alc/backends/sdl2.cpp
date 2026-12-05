/**
 * OpenAL cross platform audio library
 * Copyright (C) 2018 by authors.
 * This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Library General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public
 *  License along with this library; if not, write to the
 *  Free Software Foundation, Inc.,
 *  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 * Or go to http://www.gnu.org/copyleft/lgpl.html
 */

#include "config.h"

#include "pragmadefs.h"

DIAGNOSTIC_PUSH
std_pragma("GCC diagnostic ignored \"-Wold-style-cast\"")
#include "SDL.h"
DIAGNOSTIC_POP

#if HAVE_CXXMODULES
import common.std;

import alc.events;
import backends.base;
import backends.exception;
import core.devformat;
import core.device;
import gsl;
import numeric;
import zudl;

#else

#include <string>
#include <string_view>
#include <vector>

#include "alc/backends/base.hpp"
#include "alc/backends/exception.hpp"
#include "alc/events.hpp"
#include "core/devformat.hpp"
#include "core/device.h"
#include "gsl/gsl"
#include "numeric.hpp"
#include "zudl.hpp"
#endif


namespace {

using namespace std::string_view_literals;

[[nodiscard]] constexpr auto getDefaultDeviceName() noexcept -> std::string_view
{ return "Default Device"sv; }

struct Sdl2Backend final : BackendBase {
    using BackendBase::BackendBase;
    ~Sdl2Backend() override;

    void audioCallback(Uint8 *stream, int len) noexcept;

    void open(std::string_view name) override;
    auto reset() -> bool override;
    void start() override;
    void stop() override;

    std::string mSDLName;
    SDL_AudioDeviceID mDeviceID{0u};
    unsigned mFrameSize{0};
};

Sdl2Backend::~Sdl2Backend()
{
    if(mDeviceID)
        SDL_CloseAudioDevice(mDeviceID);
    mDeviceID = 0;
}

void Sdl2Backend::audioCallback(Uint8 *const stream, int const len) noexcept
{
    const auto ulen = gsl::narrow_cast<unsigned>(len);
    mDevice.renderSamples(stream, ulen / mFrameSize, mDevice.channelsFromFmt());
}

void Sdl2Backend::open(std::string_view name)
{
    auto want = SDL_AudioSpec{};
    want.freq = static_cast<int>(mDevice.mSampleRate);
    switch(mDevice.FmtType)
    {
    case DevFmtType::UByte: want.format = AUDIO_U8; break;
    case DevFmtType::Byte: want.format = AUDIO_S8; break;
    case DevFmtType::UShort: want.format = AUDIO_U16SYS; break;
    case DevFmtType::Short: want.format = AUDIO_S16SYS; break;
    case DevFmtType::UInt: [[fallthrough]];
    case DevFmtType::Int: want.format = AUDIO_S32SYS; break;
    case DevFmtType::Float: want.format = AUDIO_F32; break;
    }
    want.channels = al::saturating_cast<Uint8>(mDevice.channelsFromFmt());
    want.samples = static_cast<Uint16>(std::min(mDevice.mUpdateSize, 8192u));
    want.callback = [](void *const ptr, Uint8 *const stream, int const len) noexcept
    { return static_cast<Sdl2Backend*>(ptr)->audioCallback(stream, len); };
    want.userdata = this;

    /* Passing nullptr to SDL_OpenAudioDevice opens a default, which isn't
     * necessarily the first in the list.
     */
    auto have = SDL_AudioSpec{};
    const auto defaultDeviceName = getDefaultDeviceName();
    if(name.empty() || name == defaultDeviceName)
    {
        name = defaultDeviceName;
        mSDLName.clear();
        mDeviceID = SDL_OpenAudioDevice(nullptr, SDL_FALSE, &want, &have,
            SDL_AUDIO_ALLOW_ANY_CHANGE);
    }
    else
    {
        mSDLName = name;
        mDeviceID = SDL_OpenAudioDevice(mSDLName.c_str(), SDL_FALSE, &want, &have,
            SDL_AUDIO_ALLOW_ANY_CHANGE);
    }
    if(!mDeviceID)
        throw al::backend_exception{al::backend_error::NoDevice, "{}", SDL_GetError()};

    auto devtype = DevFmtType{};
    switch(have.format)
    {
    case AUDIO_U8:     devtype = DevFmtType::UByte;  break;
    case AUDIO_S8:     devtype = DevFmtType::Byte;   break;
    case AUDIO_U16SYS: devtype = DevFmtType::UShort; break;
    case AUDIO_S16SYS: devtype = DevFmtType::Short;  break;
    case AUDIO_S32SYS: devtype = DevFmtType::Int;    break;
    case AUDIO_F32SYS: devtype = DevFmtType::Float;  break;
    default:
        throw al::backend_exception{al::backend_error::DeviceError,
            "Unhandled SDL format: {:#04x}", have.format};
    }

    mFrameSize = BytesFromDevFmt(devtype) * have.channels;

    mDeviceName = name;
}

auto Sdl2Backend::reset() -> bool
{
    if(mDeviceID)
        SDL_CloseAudioDevice(mDeviceID);
    mDeviceID = 0;

    auto want = SDL_AudioSpec{};
    want.freq = al::saturating_cast<int>(mDevice.mSampleRate);
    switch(mDevice.FmtType)
    {
    case DevFmtType::UByte: want.format = AUDIO_U8; break;
    case DevFmtType::Byte: want.format = AUDIO_S8; break;
    case DevFmtType::UShort: want.format = AUDIO_U16SYS; break;
    case DevFmtType::Short: want.format = AUDIO_S16SYS; break;
    case DevFmtType::UInt: [[fallthrough]];
    case DevFmtType::Int: want.format = AUDIO_S32SYS; break;
    case DevFmtType::Float: want.format = AUDIO_F32; break;
    }
    want.channels = al::saturating_cast<Uint8>(mDevice.channelsFromFmt());
    want.samples = al::saturating_cast<Uint16>(std::min(mDevice.mUpdateSize, 8192u));
    want.callback = [](void *const ptr, Uint8 *const stream, int const len) noexcept
    { return static_cast<Sdl2Backend*>(ptr)->audioCallback(stream, len); };
    want.userdata = this;

    auto have = SDL_AudioSpec{};
    if(mSDLName.empty())
    {
        mDeviceID = SDL_OpenAudioDevice(nullptr, SDL_FALSE, &want, &have,
            SDL_AUDIO_ALLOW_ANY_CHANGE);
    }
    else
    {
        mDeviceID = SDL_OpenAudioDevice(mSDLName.c_str(), SDL_FALSE, &want, &have,
            SDL_AUDIO_ALLOW_ANY_CHANGE);
    }
    if(!mDeviceID)
        throw al::backend_exception{al::backend_error::NoDevice, "{}", SDL_GetError()};

    if(have.channels != mDevice.channelsFromFmt())
    {
        /* SDL guarantees these layouts for the given channel count. */
        if(have.channels == 8)
            mDevice.FmtChans = DevFmtChannels::X71;
        else if(have.channels == 7)
            mDevice.FmtChans = DevFmtChannels::X61;
        else if(have.channels == 6)
            mDevice.FmtChans = DevFmtChannels::X51;
        else if(have.channels == 4)
            mDevice.FmtChans = DevFmtChannels::Quad;
        else if(have.channels >= 2)
            mDevice.FmtChans = DevFmtChannels::Stereo;
        else if(have.channels == 1)
            mDevice.FmtChans = DevFmtChannels::Mono;
        else
            throw al::backend_exception{al::backend_error::DeviceError,
                "Unhandled SDL channel count: {}", int{have.channels}};
        mDevice.mAmbiOrder = 0;
    }

    switch(have.format)
    {
    case AUDIO_U8:     mDevice.FmtType = DevFmtType::UByte;  break;
    case AUDIO_S8:     mDevice.FmtType = DevFmtType::Byte;   break;
    case AUDIO_U16SYS: mDevice.FmtType = DevFmtType::UShort; break;
    case AUDIO_S16SYS: mDevice.FmtType = DevFmtType::Short;  break;
    case AUDIO_S32SYS: mDevice.FmtType = DevFmtType::Int;    break;
    case AUDIO_F32SYS: mDevice.FmtType = DevFmtType::Float;  break;
    default:
        throw al::backend_exception{al::backend_error::DeviceError,
            "Unhandled SDL format: {:#04x}", have.format};
    }

    mFrameSize = BytesFromDevFmt(mDevice.FmtType) * have.channels;

    if(have.freq < int{MinOutputRate})
        throw al::backend_exception{al::backend_error::DeviceError,
            "Unhandled SDL sample rate: {}", have.freq};

    mDevice.mSampleRate = static_cast<unsigned>(have.freq);
    mDevice.mUpdateSize = have.samples;
    mDevice.mBufferSize = std::max(have.size/mFrameSize, mDevice.mUpdateSize*2u);

    setDefaultWFXChannelOrder();

    return true;
}

void Sdl2Backend::start()
{ SDL_PauseAudioDevice(mDeviceID, 0); }

void Sdl2Backend::stop()
{ SDL_PauseAudioDevice(mDeviceID, 1); }

} // namespace

auto SDL2BackendFactory::getFactory() -> BackendFactory&
{
    static SDL2BackendFactory factory{};
    return factory;
}

auto SDL2BackendFactory::init() -> bool
{ return (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0); }

auto SDL2BackendFactory::querySupport(BackendType const type) -> bool
{ return type == BackendType::Playback; }

auto SDL2BackendFactory::queryEventSupport(alc::EventType const event, BackendType const type)
    -> alc::EventSupport
{ return BackendFactory::queryEventSupport(event, type); }

auto SDL2BackendFactory::enumerate(BackendType const type) -> std::vector<std::string>
{
    auto outnames = std::vector<std::string>{};

    if(type != BackendType::Playback)
        return outnames;

    auto num_devices = SDL_GetNumAudioDevices(SDL_FALSE);
    if(num_devices <= 0)
        return outnames;

    outnames.reserve(gsl::narrow_cast<unsigned>(num_devices)+1_uz);
    outnames.emplace_back(getDefaultDeviceName());
    for(int i{0};i < num_devices;++i)
    {
        if(auto *const name = SDL_GetAudioDeviceName(i, SDL_FALSE))
            outnames.emplace_back(name);
        else
            outnames.emplace_back("Unknown Device Name #"+std::to_string(i));
    }
    return outnames;
}

auto SDL2BackendFactory::createBackend(DeviceBase &device, BackendType const type) -> BackendPtr
{
    if(type == BackendType::Playback)
        return BackendPtr{new Sdl2Backend{device}};
    return nullptr;
}
