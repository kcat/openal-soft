/**
 * OpenAL cross platform audio library
 * Copyright (C) 2011 by Chris Robinson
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

#if HAVE_CXXMODULES
import common.std;

import alc.events;
import backends.base;
import core.device;

#else

#include <string_view>
#include <vector>

#include "alc/backends/base.hpp"
#include "alc/events.hpp"
#include "core/device.h"
#endif


namespace {

struct LoopbackBackend final : BackendBase {
    using BackendBase::BackendBase;

    void open(std::string_view name) override;
    auto reset() -> bool override;
    void start() override;
    void stop() override;
};


void LoopbackBackend::open(std::string_view const name)
{
    mDeviceName = name;
}

auto LoopbackBackend::reset() -> bool
{
    setDefaultWFXChannelOrder();
    return true;
}

void LoopbackBackend::start()
{ }

void LoopbackBackend::stop()
{ }

} // namespace


auto LoopbackBackendFactory::init() -> bool
{ return true; }

auto LoopbackBackendFactory::querySupport(BackendType) -> bool
{ return true; }

auto LoopbackBackendFactory::queryEventSupport(alc::EventType const event, BackendType const type)
    -> alc::EventSupport
{ return BackendFactory::queryEventSupport(event, type); }

auto LoopbackBackendFactory::enumerate(BackendType) -> std::vector<std::string>
{ return {}; }

auto LoopbackBackendFactory::createBackend(DeviceBase &device, BackendType) -> BackendPtr
{ return BackendPtr{new LoopbackBackend{device}}; }

auto LoopbackBackendFactory::getFactory() -> BackendFactory&
{
    static LoopbackBackendFactory factory{};
    return factory;
}
