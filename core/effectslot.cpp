
#include "config.h"

#include <cstddef>

#if HAVE_CXXMODULES
import common.std;

import core.context;
import core.effectslot;
import flexarray;

#else

#include <memory>

#include "core/context.h"
#include "core/effectslot.h"
#include "flexarray.hpp"
#endif

auto EffectSlotBase::CreatePtrArray(std::size_t const count) -> std::unique_ptr<EffectSlotArray>
{
    return std::unique_ptr<EffectSlotArray>{new(FamCount{count}) EffectSlotArray(count)};
}
