module;

#include "core/mixer.hpp"

export module core.mixer;

export {
    using ::MixerOutFunc;
    using ::MixSamplesOut;

    using ::MixerOneFunc;
    using ::MixSamplesOne;
    using ::MixSamples;

    using ::CalcAmbiCoeffs;
    using ::CalcDirectionCoeffs;
    using ::CalcAngleCoeffs;
    using ::ComputePanGains;
}
