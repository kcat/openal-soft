module;

#include "core/cpu_caps.hpp"

export module core.cpu_caps;

export {
    using ::CPUCap;

    using ::CPUCapBitset;
    using ::CPUCapFlags;

    using ::CPUInfo;
    using ::GetCPUInfo;
}
