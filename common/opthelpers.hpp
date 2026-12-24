#ifndef OPTHELPERS_HPP
#define OPTHELPERS_HPP

#include <concepts>
#include <functional>
#include <source_location>
#include <type_traits>
#if defined(_WIN32)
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
    [[noreturn]] inline
    auto assert_failure(char const*const condition [[maybe_unused]],
        std::source_location const location [[maybe_unused]] = std::source_location::current())
        noexcept -> void
    {
        /* Touching internals to report assertion failures for libstdc++,
         * libc++, and MS STL, without relying on assert() that's compiled away
         * with NDEBUG.
         */
#if defined(_WIN32)
#if defined(_DEBUG)
        if(_CrtDbgReport(_CRT_ASSERT, location.file_name(), static_cast<int>(location.line()),
            nullptr, "%s: Assertion '%s' failed", location.function_name(), condition) == 1)
            __debugbreak();
#endif
        __fastfail(5/*FAST_FAIL_INVALID_ARG*/);

#elif defined(__GLIBCXX__)

#if defined(_GLIBCXX_VERBOSE_ASSERT)
        std::__glibcxx_assert_fail(location.file_name(), static_cast<int>(location.line()),
            location.function_name(), condition);
#else
        __builtin_abort();
#endif

#elif defined(_LIBCPP_VERSION)

#if defined(_LIBCPP_ASSERTION_SEMANTIC)                                       \
    && (_LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_IGNORE       \
        || _LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_QUICK_ENFORCE)
        __builtin_trap();

#else

        _LIBCPP_VERBOSE_ABORT("%s:%u: %s: Assertion '%s' failed\n", location.file_name(),
            location.line(), location.function_name(), condition);
#endif

#else

        std::abort();
#endif
    }
}

#endif /* OPTHELPERS_HPP */
