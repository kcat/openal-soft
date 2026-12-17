#ifndef ALC_FUNCALIAS_MACROS_HPP
#define ALC_FUNCALIAS_MACROS_HPP

#include "opthelper_macros.hpp"

#if defined(__linux__) && !defined(AL_LIBTYPE_STATIC) && __has_cpp_attribute(gnu::alias)
#define DefineFuncAlias(Name) extern "C" DECL_HIDDEN [[gnu::alias(#Name)]] decltype(Name) Name##_hidden;
#else
#define DefineFuncAlias(Name)
#endif

#endif /* ALC_FUNCALIAS_MACROS_HPP */
