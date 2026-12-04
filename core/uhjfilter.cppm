module;

#include "core/uhjfilter.hpp"

export module core.uhjfilter;

export {
    using ::DecoderBase;
    using ::EncoderBase;

    using ::UhjQualityType;
    using ::UhjDecodeQuality;
    using ::UhjEncodeQuality;

    using ::UhjEncoder;
    using ::UhjEncoder256;
    using ::UhjEncoder512;
    using ::UhjEncoderIIR;

    using ::UhjDecoder;
    using ::UhjDecoder256;
    using ::UhjDecoder512;
    using ::UhjDecoderIIR;

    using ::UhjStereoDecoder;
    using ::UhjStereoDecoder256;
    using ::UhjStereoDecoder512;
    using ::UhjStereoDecoderIIR;
}
