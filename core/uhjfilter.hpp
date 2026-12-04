#ifndef CORE_UHJFILTER_HPP
#define CORE_UHJFILTER_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include "core/allpass_iir.hpp"
#include "core/bufferline.h"
#include "core/decoderbase.hpp"
#include "core/encoderbase.hpp"
#include "opthelper_macros.hpp"


enum class UhjQualityType : std::uint8_t {
    IIR = 0,
    FIR256,
    FIR512,
    Default = IIR
};

inline auto UhjDecodeQuality = UhjQualityType::Default;
inline auto UhjEncodeQuality = UhjQualityType::Default;


template<std::size_t N>
struct UhjEncoder final : EncoderBase {
    struct Tag { using encoder_t = UhjEncoder; };

    static constexpr auto sFftLength = std::size_t{256};
    static constexpr auto sSegmentSize = sFftLength/2u;
    static constexpr auto sNumSegments = N/sSegmentSize;
    static constexpr auto sFilterDelay = N/2u + sSegmentSize;

    static consteval auto TypeName() noexcept -> std::string_view
    {
        if constexpr(N == 256)
            return "FIR-256";
        else if constexpr(N == 512)
            return "FIR-512";
    }

    /* Delays and processing storage for the input signal. */
    alignas(16) std::array<float,BufferLineSize+sFilterDelay> mW{};
    alignas(16) std::array<float,BufferLineSize+sFilterDelay> mX{};
    alignas(16) std::array<float,BufferLineSize+sFilterDelay> mY{};

    alignas(16) std::array<float,BufferLineSize> mS{};
    alignas(16) std::array<float,BufferLineSize> mD{};

    /* History and temp storage for the convolution filter. */
    std::size_t mFifoPos{}, mCurrentSegment{};
    alignas(16) std::array<float,sFftLength> mWXInOut{};
    alignas(16) std::array<float,sFftLength> mFftBuffer{};
    alignas(16) std::array<float,sFftLength> mWorkData{};
    alignas(16) std::array<float,sFftLength*sNumSegments> mWXHistory{};

    alignas(16) std::array<std::array<float,sFilterDelay>,2> mDirectDelay{};

    auto getDelay() noexcept -> std::size_t final { return sFilterDelay; }

    /**
     * Encodes a 2-channel UHJ (stereo-compatible) signal from a B-Format input
     * signal. The input must use FuMa channel ordering and N3D scaling.
     */
    auto encode(std::span<float> LeftOut, std::span<float> RightOut,
        std::span<const std::span<const float>> InSamples) noexcept NONBLOCKING -> void final;
};
using UhjEncoder256 = UhjEncoder<256>;
using UhjEncoder512 = UhjEncoder<512>;

struct UhjEncoderIIR final : EncoderBase {
    struct Tag { using encoder_t = UhjEncoderIIR; };

    static constexpr auto sFilterDelay = std::size_t{1};

    static consteval auto TypeName() noexcept -> std::string_view
    { return "IIR"; }

    /* Processing storage for the input signal. */
    alignas(16) std::array<float,BufferLineSize+1> mS{};
    alignas(16) std::array<float,BufferLineSize+1> mD{};
    alignas(16) std::array<float,BufferLineSize+sFilterDelay> mWX{};
    alignas(16) std::array<float,BufferLineSize+sFilterDelay> mTemp{};
    float mDelayWX{}, mDelayY{};

    AllPassFilter mFilter1WX;
    AllPassFilter mFilter2WX;
    AllPassFilter mFilter1Y;

    std::array<AllPassFilter,2> mFilter1Direct;
    std::array<float,2> mDirectDelay{};

    auto getDelay() noexcept -> std::size_t final { return sFilterDelay; }

    /**
     * Encodes a 2-channel UHJ (stereo-compatible) signal from a B-Format input
     * signal. The input must use FuMa channel ordering and N3D scaling.
     */
    auto encode(std::span<float> LeftOut, std::span<float> RightOut,
        std::span<const std::span<const float>> InSamples) noexcept NONBLOCKING -> void final;
};


template<std::size_t N>
struct UhjDecoder final : DecoderBase {
    struct Tag { using decoder_t = UhjDecoder; };

    /* The number of extra sample frames needed for input. */
    static constexpr auto sInputPadding = N / 2u;

    alignas(16) std::array<float,BufferLineSize+sInputPadding> mS{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mD{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mT{};

    alignas(16) std::array<float,sInputPadding-1> mDTHistory{};
    alignas(16) std::array<float,sInputPadding-1> mSHistory{};

    alignas(16) std::array<float,BufferLineSize + sInputPadding*2u> mTemp{};

    /**
     * Decodes a 3- or 4-channel UHJ signal into a B-Format signal with FuMa
     * channel ordering and N3D scaling. For 3-channel, the 3rd channel may be
     * attenuated by 'n', where 0 <= n <= 1. So to decode 2-channel UHJ, supply
     * 3 channels with the 3rd channel silent (n=0). The B-Format signal
     * reconstructed from 2-channel UHJ should not be run through a normal
     * B-Format decoder, as it needs different shelf filters.
     */
    void decode(std::span<std::span<float>> samples, bool updateState) noexcept NONBLOCKING final;
};
using UhjDecoder256 = UhjDecoder<256>;
using UhjDecoder512 = UhjDecoder<512>;

struct UhjDecoderIIR final : DecoderBase {
    struct Tag { using decoder_t = UhjDecoderIIR; };

    /* These IIR decoder filters normally have a 1-sample delay on the non-
     * filtered components. However, the filtered components are made to skip
     * the first output sample and take one future sample, which puts it ahead
     * by one sample. The first filtered output sample is cut to align it with
     * the first non-filtered sample, similar to the FIR filters.
     */
    static constexpr auto sInputPadding = std::size_t{1};

    bool mFirstRun{true};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mS{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mD{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mTemp{};

    AllPassFilter mFilter1S;
    AllPassFilter mFilter2DT;
    AllPassFilter mFilter1DT;
    AllPassFilter mFilter2S;
    AllPassFilter mFilter1Q;

    void decode(std::span<std::span<float>> samples, bool updateState) noexcept NONBLOCKING final;
};

template<std::size_t N>
struct UhjStereoDecoder final : DecoderBase {
    struct Tag { using decoder_t = UhjStereoDecoder; };

    static constexpr auto sInputPadding = N / 2u;

    float mCurrentWidth{-1.0f};

    alignas(16) std::array<float,BufferLineSize+sInputPadding> mS{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mD{};

    alignas(16) std::array<float,sInputPadding-1> mDTHistory{};
    alignas(16) std::array<float,sInputPadding-1> mSHistory{};

    alignas(16) std::array<float,BufferLineSize + sInputPadding*2u> mTemp{};

    /**
     * Applies Super Stereo processing on a stereo signal to create a B-Format
     * signal with FuMa channel ordering and N3D scaling. The samples span
     * should contain 3 channels, the first two being the left and right stereo
     * channels, and the third left empty.
     */
    void decode(std::span<std::span<float>> samples, bool updateState) noexcept NONBLOCKING final;
};
using UhjStereoDecoder256 = UhjStereoDecoder<256>;
using UhjStereoDecoder512 = UhjStereoDecoder<512>;

struct UhjStereoDecoderIIR final : DecoderBase {
    struct Tag { using decoder_t = UhjStereoDecoderIIR; };

    static constexpr auto sInputPadding = std::size_t{1};

    bool mFirstRun{true};
    float mCurrentWidth{-1.0f};

    alignas(16) std::array<float,BufferLineSize+sInputPadding> mS{};
    alignas(16) std::array<float,BufferLineSize+sInputPadding> mD{};
    alignas(16) std::array<float,BufferLineSize> mTemp{};

    AllPassFilter mFilter1S;
    AllPassFilter mFilter2D;
    AllPassFilter mFilter1D;
    AllPassFilter mFilter2S;

    void decode(std::span<std::span<float>> samples, bool updateState) noexcept NONBLOCKING final;
};

#endif /* CORE_UHJFILTER_HPP */
