#ifndef CORE_MASTERING_HPP
#define CORE_MASTERING_HPP

#include <array>
#include <cstdint>
#include <memory>
#include <span>

#include "bitset.hpp"
#include "bufferline.h"
#include "vector.hpp"

struct SlidingHold;


/* General topology and basic automation was based on the following paper:
 *
 *   D. Giannoulis, M. Massberg and J. D. Reiss,
 *   "Parameter Automation in a Dynamic Range Compressor,"
 *   Journal of the Audio Engineering Society, v61 (10), Oct. 2013
 *
 * Available (along with supplemental reading) at:
 *
 *   http://c4dm.eecs.qmul.ac.uk/audioengineering/compressors/
 */
class Compressor {
    struct AutoFlags {
        bool Knee : 1;
        bool Attack : 1;
        bool Release : 1;
        bool PostGain : 1;
        bool Declip : 1;
    };
    AutoFlags mAuto{};

    unsigned mLookAhead{0};

    float mPreGain{0.0f};
    float mPostGain{0.0f};

    float mThreshold{0.0f};
    float mSlope{0.0f};
    float mKnee{0.0f};

    float mAttack{0.0f};
    float mRelease{0.0f};

    alignas(16) std::array<float, BufferLineSize*2> mSideChain{};
    alignas(16) std::array<float, BufferLineSize> mCrestFactor{};

    std::unique_ptr<SlidingHold> mHold;
    al::vector<FloatBufferLine, 16> mDelay;

    float mCrestCoeff{0.0f};
    float mGainEstimate{0.0f};
    float mAdaptCoeff{0.0f};

    float mLastPeakSq{0.0f};
    float mLastRmsSq{0.0f};
    float mLastRelease{0.0f};
    float mLastAttack{0.0f};
    float mLastGainDev{0.0f};

    void gainCompressor(unsigned SamplesToDo);

    struct PrivateToken { explicit PrivateToken() = default; };
public:
    enum class Flags {
        AutoKnee, AutoAttack, AutoRelease, AutoPostGain, AutoDeclip,
        MaxValue = AutoDeclip
    };
    using FlagBits = al::bitset<Flags>;

    /** Parameters for initializing the compressor. */
    struct Params {
        std::uint32_t NumChans; /**< Number of channels to process. */
        float SampleRate; /**< Sample rate to process. */
        FlagBits AutoFlags; /**< Flags to automate specific parameters:
            * AutoKnee - automate the knee width parameter
            * AutoAttack - automate the attack time parameter
            * AutoRelease - automate the release time parameter
            * AutoPostGain - automate the make-up (post) gain parameter
            * AutoDeclip - automate clipping reduction. Ignored when not
            *              automating make-up gain
            */
        float LookAheadTime; /**< Look-ahead time (in seconds). */
        float HoldTime; /**< Peak hold-time (in seconds). */
        float PreGainDb; /**< Gain applied before detection (in dB). */
        float PostGainDb; /**< Make-up gain applied after compression (in dB). */
        float ThresholdDb; /**< Triggering threshold (in dB). */
        float Ratio; /**< Compression ratio (x:1). Set to INFINITY for true
            * limiting. Ignored when automating knee width.
            */
        float KneeDb; /**< Knee width (in dB). Ignored when automating knee
            * width.
            */
        float AttackTime; /**< Attack time (in seconds). Acts as a maximum when
            * automating attack time.
            */
        float ReleaseTime; /**< Release time (in seconds). Acts as a maximum
            * when automating release time.
            */
    };

    Compressor() = delete;
    explicit Compressor(PrivateToken, Params const& params);
    ~Compressor();

    Compressor(const Compressor&) = delete;
    auto operator=(const Compressor&) -> Compressor& = delete;

    void process(unsigned SamplesToDo, std::span<FloatBufferLine> InOut) noexcept NONBLOCKING;
    [[nodiscard]] auto getLookAhead() const noexcept -> unsigned { return mLookAhead; }

    static auto Create(Params const& params) -> std::unique_ptr<Compressor>;
};
using CompressorPtr = std::unique_ptr<Compressor>;

#endif /* CORE_MASTERING_HPP */
