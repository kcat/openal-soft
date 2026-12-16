#ifndef OPTHELPER_MACROS_HPP
#define OPTHELPER_MACROS_HPP

#ifdef __has_builtin
#define HAS_BUILTIN __has_builtin
#else
#define HAS_BUILTIN(x) (0)
#endif

#ifndef __has_cpp_attribute
#define __has_cpp_attribute(x) (0)
#endif

#ifdef __GNUC__
#define FORCE_INLINE [[gnu::always_inline]] inline
#define NOINLINE [[gnu::noinline]]
#elif defined(_MSC_VER)
#define FORCE_INLINE __forceinline
#define NOINLINE __declspec(noinline)
#else
#define FORCE_INLINE inline
#define NOINLINE
#endif

#if __has_cpp_attribute(gnu::aligned)
#define GNU_ALIGNED(x) [[gnu::aligned(x)]]
#else
#define GNU_ALIGNED(x)
#endif

/* Unlike the likely attribute, ASSUME requires the condition to be true or
 * else it invokes undefined behavior. It's essentially an assert without
 * actually checking the condition at run-time, allowing for stronger
 * optimizations than the likely attribute.
 */
#if HAS_BUILTIN(__builtin_assume)
#define ASSUME __builtin_assume
#elif defined(_MSC_VER)
#define ASSUME __assume
#elif __has_cpp_attribute(assume)
#define ASSUME(x) [[assume(x)]]
#elif HAS_BUILTIN(__builtin_unreachable)
#define ASSUME(x) do { if(x) break; __builtin_unreachable(); } while(false)
#else
#define ASSUME(x) (static_cast<void>(0))
#endif

#if !defined(_WIN32) && __has_cpp_attribute(gnu::visibility)
#define DECL_HIDDEN [[gnu::visibility("hidden")]]
#else
#define DECL_HIDDEN
#endif

#if __has_cpp_attribute(clang::lifetimebound)
#define LIFETIMEBOUND [[clang::lifetimebound]]
#elif __has_cpp_attribute(msvc::lifetimebound)
#define LIFETIMEBOUND [[msvc::lifetimebound]]
#elif __has_cpp_attribute(lifetimebound)
#define LIFETIMEBOUND [[lifetimebound]]
#else
#define LIFETIMEBOUND
#endif

#if __has_cpp_attribute(clang::nonblocking) && !defined(_MSVC_STL_UPDATE)
#define NONBLOCKING [[clang::nonblocking]]
#define BLOCKING [[clang::blocking]]
#else
#define NONBLOCKING
#define BLOCKING
#endif

#if defined(__clang__) && (__clang_major__ >= (defined(__APPLE__) ? 17 : 20))
#define IGNORE_FUNCTION_EFFECTS(...) _Pragma("clang diagnostic push") \
    _Pragma("clang diagnostic ignored \"-Wfunction-effects\"") \
    __VA_ARGS__ \
    _Pragma("clang diagnostic pop")
#else
#define IGNORE_FUNCTION_EFFECTS(...) __VA_ARGS__
#endif

#if defined(__GLIBCXX__)
#if defined(_GLIBCXX_VERBOSE_ASSERT)
#define ASSERT_FAIL(x) al::detail::assert_failure(__FILE__, __LINE__, __PRETTY_FUNCTION__, #x)
#else
#define ASSERT_FAIL(x) __builtin_abort()
#endif

#elif defined(_LIBCPP_VERSION)

#if defined(_LIBCPP_ASSERTION_SEMANTIC)                                       \
    && (_LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_IGNORE       \
        || _LIBCPP_ASSERTION_SEMANTIC == _LIBCPP_ASSERTION_SEMANTIC_QUICK_ENFORCE)
#define ASSERT_FAIL(x) __builtin_trap()

#else

#define ASSERT_FAIL(x) al::detail::assert_failure(__FILE__, __LINE__, __PRETTY_FUNCTION__, #x)
#endif

#elif defined(_MSVC_STL_UPDATE)

#if defined(_DEBUG)
#define ASSERT_FAIL(x) al::detail::assert_failure(L"" __FILE__, __LINE__, L"" __FUNCSIG__, L"" #x)
#else
extern "C" __declspec(noreturn) void __fastfail(unsigned);
#define ASSERT_FAIL(x) __fastfail(5/*FAST_FAIL_INVALID_ARG*/)
#endif

#else

#define ASSERT_FAIL(x) std::abort()
#endif

#if HAS_BUILTIN(__builtin_expect)
#define assert_check(x) do {                                                  \
    if(__builtin_expect(static_cast<bool>(x), true) == false)                 \
        ASSERT_FAIL(x);                                                       \
} while(false)

#else

#define assert_check(x) do {                                                  \
    if(static_cast<bool>(x) == false) [[unlikely]]                            \
        ASSERT_FAIL(x);                                                       \
} while(false)
#endif

#endif /* OPTHELPER_MACROS_HPP */
