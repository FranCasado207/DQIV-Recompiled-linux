#pragma once
// The part of the Win32 fiber API that NitroThreads.cpp uses, over ucontext.
#include "LinuxPlatform.hpp"
#include <cstddef>
#include <pthread.h>
#include <stdexcept>
#include <ucontext.h>

#define VOID void
#define WINAPI
#define FIBER_FLAG_FLOAT_SWITCH 0
using DWORD = unsigned long;

namespace pc::fibers {
struct Fiber {
    ucontext_t context{};
    StackBounds stack{};
    void (*entry)(void*) = nullptr;
    void* parameter = nullptr;
};

inline thread_local Fiber* running = nullptr;

// Entry functions never return and let no exception out.
inline void start() {
    running->entry(running->parameter);
}
} // namespace pc::fibers

inline DWORD GetCurrentThreadId() {
    return static_cast<DWORD>(pthread_self());
}

inline bool IsThreadAFiber() {
    return pc::fibers::running != nullptr;
}

inline void* GetCurrentFiber() {
    return pc::fibers::running;
}

inline void* ConvertThreadToFiberEx(void*, int) {
    auto* fiber = new pc::fibers::Fiber;
    fiber->stack = pc::currentStack();
    pc::fibers::running = fiber;
    return fiber;
}

inline void ConvertFiberToThread() {
    delete pc::fibers::running;
    pc::fibers::running = nullptr;
}

inline void* CreateFiberEx(std::size_t, std::size_t reserve, int, void (*entry)(void*), void* parameter) {
    auto* fiber = new pc::fibers::Fiber;
    try {
        // Twice the Windows reserve: GCC's frames may be larger than MSVC's.
        fiber->stack = pc::mapStack(reserve * 2);
    } catch (const std::runtime_error&) {
        delete fiber;
        return nullptr;
    }
    fiber->entry = entry;
    fiber->parameter = parameter;
    getcontext(&fiber->context);
    fiber->context.uc_stack.ss_sp = reinterpret_cast<void*>(fiber->stack.low);
    fiber->context.uc_stack.ss_size = fiber->stack.high - fiber->stack.low;
    fiber->context.uc_link = nullptr;
    makecontext(&fiber->context, pc::fibers::start, 0);
    return fiber;
}

inline void SwitchToFiber(void* pointer) {
    auto* from = pc::fibers::running;
    auto* to = static_cast<pc::fibers::Fiber*>(pointer);
    pc::fibers::running = to;
    pc::currentStack() = to->stack;
    swapcontext(&from->context, &to->context);
}

inline void DeleteFiber(void* pointer) {
    auto* fiber = static_cast<pc::fibers::Fiber*>(pointer);
    pc::unmapStack(fiber->stack);
    delete fiber;
}
