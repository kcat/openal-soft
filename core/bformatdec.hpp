#ifndef CORE_BFORMATDEC_HPP
#define CORE_BFORMATDEC_HPP

#include <array>
#include <cstddef>
#include <span>
#include <variant>
#include <vector>

#include "core/ambidefs.h"
#include "core/bufferline.h"
#include "core/devformat.hpp"
#include "core/filters/splitter.hpp"
#include "opthelper_macros.hpp"


using ChannelDec = std::array<float,MaxAmbiChannels>;

class BFormatDec {
    static constexpr std::size_t sHFBand{0};
    static constexpr std::size_t sLFBand{1};
    static constexpr std::size_t sNumBands{2};

    struct ChannelDecoderSingle {
        std::array<float,MaxOutputChannels> mGains{};
    };
    using SBandDecoderVector = std::vector<ChannelDecoderSingle>;

    struct ChannelDecoderDual {
        BandSplitter mXOver;
        std::array<std::array<float,MaxOutputChannels>,sNumBands> mGains{};
    };
    using DBandDecoderVector = std::vector<ChannelDecoderDual>;

    alignas(16) std::array<FloatBufferLine,2> mSamples{};

    std::variant<SBandDecoderVector,DBandDecoderVector> mChannelDec;

public:
    BFormatDec(size_t inchans, std::span<const ChannelDec> coeffs,
        std::span<const ChannelDec> coeffslf, float xover_f0norm);

    /* Decodes the ambisonic input to the given output channels. */
    void process(std::span<FloatBufferLine> OutBuffer,
        std::span<const FloatBufferLine> InSamples, size_t SamplesToDo) noexcept NONBLOCKING;
};

#endif /* CORE_BFORMATDEC_HPP */
