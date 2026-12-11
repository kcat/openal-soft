
#include "config.h"

#include "version.h"

#if HAVE_CXXMODULES
import common.std;

import alc.version_strings;

#if __has_cpp_attribute(gnu::const)
#define GNU_CONST [[gnu::const]]
#else
#define GNU_CONST
#endif

#else

#include <array>

#include "alc/version_strings.hpp"
#endif

GNU_CONST [[nodiscard]]
auto GetLibraryVersionString() noexcept -> char const* { return "1.1 ALSOFT " ALSOFT_VERSION; }

GNU_CONST [[nodiscard]]
auto GetBuildVersionString() noexcept -> char const* { return ALSOFT_VERSION; }

GNU_CONST [[nodiscard]]
auto GetCommitVersionString() noexcept -> char const*
{
    static auto constexpr git_string = std::to_array(ALSOFT_GIT_COMMIT_HASH " " ALSOFT_GIT_BRANCH);
    if constexpr(git_string.size() < 2)
        return "unknown unknown";
    else
        return git_string.data();
}
