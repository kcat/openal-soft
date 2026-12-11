#ifndef ALC_VERSION_STRINGS_HPP
#define ALC_VERSION_STRINGS_HPP

#include "opthelper_macros.hpp"
#include "zstring_view.hpp"

/* MSVC doesn't like 'const' as an attribute name to check here. */
#if !defined(_MSC_VER)
#if __has_cpp_attribute(gnu::const)
#define GNU_CONST [[gnu::const]]
#else
#define GNU_CONST
#endif

#else

#define GNU_CONST
#endif

GNU_CONST [[nodiscard]]
auto GetLibraryVersionString() noexcept -> al::zstring_view;

GNU_CONST [[nodiscard]]
auto GetBuildVersionString() noexcept -> al::zstring_view;

GNU_CONST [[nodiscard]]
auto GetBuildCommitHashString() noexcept -> al::zstring_view;

GNU_CONST [[nodiscard]]
auto GetBuildBranchString() noexcept -> al::zstring_view;

#endif /* ALC_VERSION_STRINGS_HPP */
