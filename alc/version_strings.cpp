
#include "config.h"

#include "version.h"

#if HAVE_CXXMODULES
import common.std;
import common.stdext;

import alc.version_strings;

/* MSVC doesn't like 'const' as an attribute name to check here. */
#if !defined(_MSC_VER)
#if __has_cpp_attribute(gnu::const)
#define GNU_CONST [[gnu::const]]
#endif
#endif
#if !defined(GNU_CONST)
#define GNU_CONST
#endif

#else

#include <array>

#include "alc/version_strings.hpp"
#endif

namespace {
    using namespace al::zstring_view_literals;
}

#define MAKE_ZSV2(X) X##_zsv
#define MAKE_ZSV(X) MAKE_ZSV2(X)

GNU_CONST [[nodiscard]]
auto GetLibraryVersionString() noexcept -> al::zstring_view
{ return MAKE_ZSV("1.1 ALSOFT " ALSOFT_VERSION); }

GNU_CONST [[nodiscard]]
auto GetBuildVersionString() noexcept -> al::zstring_view { return MAKE_ZSV(ALSOFT_VERSION); }

GNU_CONST [[nodiscard]]
auto GetBuildCommitHashString() noexcept -> al::zstring_view
{
    if constexpr(auto constexpr commit_string = MAKE_ZSV(ALSOFT_GIT_COMMIT_HASH);
        not commit_string.empty())
        return commit_string;
    else
        return "unknown"_zsv;
}

GNU_CONST [[nodiscard]]
auto GetBuildBranchString() noexcept -> al::zstring_view
{
    if constexpr(auto constexpr branch_string = MAKE_ZSV(ALSOFT_GIT_BRANCH);
        not branch_string.empty())
        return branch_string;
    else
        return "unknown"_zsv;
}
