module;

#include "makemhr.h"
#include "loaddef.h"
#include "loadsofa.h"

export module makemhr;

export {
    using ::MAX_FD_COUNT;
    using ::MIN_EV_COUNT;
    using ::MAX_EV_COUNT;
    using ::MIN_AZ_COUNT;
    using ::MAX_AZ_COUNT;
    using ::MIN_DISTANCE;
    using ::MAX_DISTANCE;
    using ::MIN_RATE;
    using ::MAX_RATE;
    using ::MIN_POINTS;
    using ::MAX_POINTS;
    using ::complex_d;

    using ::ChannelModeT;
    using ::ChannelTypeT;

    using ::HrirAzT;
    using ::HrirEvT;
    using ::HrirFdT;
    using ::HrirDataT;

    using ::PrepareHrirData;
    using ::MagnitudeResponse;
    using ::FftForward;
    using ::FftInverse;

    using ::LoadSofaFile;

    using ::LoadDefInput;
}
