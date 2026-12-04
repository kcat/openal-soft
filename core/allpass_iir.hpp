#ifndef CORE_ALLPASS_IIR_HPP
#define CORE_ALLPASS_IIR_HPP

#include <algorithm>
#include <array>
#include <ranges>
#include <span>


class AllPassFilter {
    struct AllPassState {
        /* Last two delayed components for direct form II. */
        std::array<float, 2> z{};
    };
    std::array<AllPassState, 4> mState;

public:
    constexpr
    auto processOne(std::span<float const, 4> const coeffs, float x) noexcept -> void
    {
        auto state = mState;
        static_assert(state.size() == coeffs.size());
        for(auto const i : std::views::iota(std::size_t{0}, coeffs.size()))
        {
            auto const y = x*coeffs[i] + state[i].z[0];
            state[i].z[0] = state[i].z[1];
            state[i].z[1] = y*coeffs[i] - x;
            x = y;
        }
        mState = state;
    }

    constexpr
    auto process(std::span<float const, 4> const coeffs, std::span<float const> const src,
        bool const updateState, std::span<float> const dst) noexcept -> void
    {
        auto state = mState;
        static_assert(state.size() == coeffs.size());
        std::ranges::transform(src | std::views::take(dst.size()), dst.begin(),
            [&state, coeffs](float x) noexcept -> float
        {
            for(auto const i : std::views::iota(std::size_t{0}, coeffs.size()))
            {
                auto const y = x*coeffs[i] + state[i].z[0];
                state[i].z[0] = state[i].z[1];
                state[i].z[1] = y*coeffs[i] - x;
                x = y;
            }
            return x;
        });
        if(updateState) [[likely]]
            mState = state;
    }
};

/* Filter coefficients for the 'base' all-pass IIR, which applies a frequency
 * dependent phase-shift of N degrees. The output of the filter requires a 1-
 * sample delay.
 */
inline auto constexpr Filter1Coeff = std::array{
    0.479400865589f, 0.876218493539f, 0.976597589508f, 0.997499255936f
};
/* Filter coefficients for the offset all-pass IIR, which applies a frequency
 * dependent phase-shift of N+90 degrees.
 */
inline auto constexpr Filter2Coeff = std::array{
    0.161758498368f, 0.733028932341f, 0.945349700329f, 0.990599156684f
};

#endif /* CORE_ALLPASS_IIR_HPP */
