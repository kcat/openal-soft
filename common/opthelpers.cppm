module;

#include "opthelpers.hpp"

export module opthelpers;

export namespace al {
    using al::dependent_false;
    using al::dependent_false_v;

    using al::to_underlying;
    using al::countof;

    using al::dereferenceable;
    using al::dereference;

    using al::assign_result;

    namespace detail {
        using detail::assert_failure;
    }
}
