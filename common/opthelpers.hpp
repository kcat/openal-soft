#ifndef OPTHELPERS_HPP
#define OPTHELPERS_HPP

#include <concepts>
#include <functional>
#include <limits>
#include <type_traits>
#if defined(_MSVC_STL_UPDATE)
#include <crtdbg.h>
#include <intrin.h>
#endif

#include "opthelper_macros.hpp"


namespace al {

template<typename>
concept dependent_false = false;

template<auto>
concept dependent_false_v = false;

template<typename T> requires(std::is_enum_v<T>) [[nodiscard]] constexpr
auto to_underlying(T const& e) noexcept -> std::underlying_type_t<T>
{ return static_cast<std::underlying_type_t<T>>(e); }

template<typename T> requires(std::is_enum_v<T>) [[nodiscard]] consteval
auto countof() noexcept -> std::size_t
{
    if constexpr(requires { T::Max; })
    {
        static_assert(not requires { T::Count; }, "Ambiguous enum type count");
        auto constexpr maxval = to_underlying(T::Max);
        static_assert(std::size_t{maxval} < std::numeric_limits<std::size_t>::max());
        return std::size_t{maxval+1};
    }
    else if constexpr(requires { T::Count; })
        return std::size_t{to_underlying(T::Count)};
    else
    {
        static_assert(dependent_false<T>, "Missing Max or Count enumeration");
        return 1;
    }
}

template<typename T>
concept dereferenceable = requires(T& p) { *p; };

struct dereference {
    template<dereferenceable T> [[nodiscard]] constexpr
    auto operator()(T&& p) const noexcept(noexcept(*std::forward<T>(p))) -> decltype(auto)
    { return *std::forward<T>(p); }
};

template<std::invocable F>
struct assign_result {
    using result_t = std::invoke_result_t<F>;
    F&& mCallable;

    [[nodiscard]] constexpr explicit(false) /* NOLINTNEXTLINE(*-explicit-constructor) */
    operator result_t() && noexcept { return std::invoke(std::forward<F>(mCallable)); }
};

} // namespace al

namespace al::detail {
#if defined(__GLIBCXX__) || defined(_LIBCPP_VERSION) || !defined(_MSVC_STL_UPDATE)
    using char_t = char;
#else
    using char_t = wchar_t;
#endif

    [[noreturn]] inline
    auto assert_failure(char_t const* fname [[maybe_unused]], int const linenum [[maybe_unused]],
        char_t const*const funcname [[maybe_unused]],
        char_t const*const condition [[maybe_unused]]) noexcept -> void
    {
        /* Touching internals to report assertion failures for libstdc++,
         * libc++, and MS STL, without relying on assert() that's compiled away
         * with NDEBUG.
         */
#if defined(__GLIBCXX__)
#if defined(_GLIBCXX_VERBOSE_ASSERT)
        std::__glibcxx_assert_fail(fname, linenum, funcname, condition);
#else
        __builtin_abort();
#endif

#elif defined(_LIBCPP_VERSION)

#if defined(_LIBCPP_ASSERTION_SEMANTIC)                                       \
    && (_LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_IGNORE       \
        || _LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_QUICK_ENFORCE)
        __builtin_trap();

#else

        _LIBCPP_VERBOSE_ABORT("%s:%d: %s: Assertion '%s' failed\n", fname, linenum, funcname,
            condition);
#endif

#elif defined(_MSVC_STL_UPDATE)

#if defined(_DEBUG)
        if(_CrtDbgReportW(2/*_CRT_ASSERT*/, fname, linenum, nullptr, L"%s: Assertion '%s' failed",
            funcname, condition) == 1)
            __debugbreak();
#endif
        __fastfail(5/*FAST_FAIL_INVALID_ARG*/);

#else

        std::abort();
#endif
    }
}

#endif /* OPTHELPERS_HPP */
