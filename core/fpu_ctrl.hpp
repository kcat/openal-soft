#ifndef CORE_FPU_CTRL_HPP
#define CORE_FPU_CTRL_HPP

#include "opthelper_macros.hpp"

class FPUCtl {
    unsigned sse_state{};
    bool in_mode{};

    [[nodiscard]]
    static auto Set() noexcept NONBLOCKING -> unsigned;
    static auto Reset(unsigned int state) noexcept NONBLOCKING -> void;

public:
    FPUCtl() noexcept : sse_state{Set()}, in_mode{true} { }
    ~FPUCtl() { if(in_mode) Reset(sse_state); }

    FPUCtl(const FPUCtl&) = delete;
    FPUCtl& operator=(const FPUCtl&) = delete;

    void enter() noexcept
    {
        if(!in_mode)
            sse_state = Set();
        in_mode = true;
    }
    void leave() noexcept
    {
        if(in_mode)
            Reset(sse_state);
        in_mode = false;
    }
};

#endif /* CORE_FPU_CTRL_HPP */
