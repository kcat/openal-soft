module;

#include "pffft.hpp"

export module pffft;

export {
    using ::PFFFT_Setup;

    using ::pffft_direction_t;
    using ::pffft_transform_t;

    using ::PFFFTSetupDeleter;
    using ::PFFFTSetupPtr;

    using ::pffft_new_setup;
    using ::pffft_transform;
    using ::pffft_transform_ordered;
    using ::pffft_zreorder;
    using ::pffft_zconvolve_scale_accumulate;
    using ::pffft_zconvolve_accumulate;
    using ::PFFFTSetup;
}
