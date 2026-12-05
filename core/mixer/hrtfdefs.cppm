module;

#include "core/mixer/hrtfdefs.hpp"

export module core.mixer.hrtfdefs;

export {
    using ::u8x2;
    using ::u32x2;
    using ::f32x2;

    using ::HrtfHistoryBits;
    using ::HrtfHistoryLength;
    using ::HrtfHistoryMask;

    using ::HrirBits;
    using ::HrirLength;
    using ::HrirMask;

    using ::MinIrLength;

    using ::HrirArray;
    using ::HrirSpan;
    using ::ConstHrirSpan;

    using ::MixHrtfFilter;
    using ::HrtfFilter;

    using ::HrtfChannelState;
}
