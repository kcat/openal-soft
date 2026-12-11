#ifndef ALC_VERSION_STRINGS_HPP
#define ALC_VERSION_STRINGS_HPP

#include "opthelper_macros.hpp"

#if __has_cpp_attribute(gnu::const)
#define GNU_CONST [[gnu::const]]
#else
#define GNU_CONST
#endif

GNU_CONST [[nodiscard]]
auto GetLibraryVersionString() noexcept -> char const*;

GNU_CONST [[nodiscard]]
auto GetBuildVersionString() noexcept -> char const*;

GNU_CONST [[nodiscard]]
auto GetCommitVersionString() noexcept -> char const*;

#endif /* ALC_VERSION_STRINGS_HPP */
