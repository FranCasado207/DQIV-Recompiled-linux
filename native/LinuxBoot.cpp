// Before the game's main (linked with --wrap=main): the address space is
// arranged as the game expects it, and main runs on a low stack.
#include "LinuxPlatform.hpp"
#include <cstdio>
#include <exception>
#include <ucontext.h>

extern "C" int __real_main(int argc, char** argv);

namespace {
ucontext_t processContext, gameContext;
int argumentCount, result;
char** arguments;

// Before other initializers allocate anything.
__attribute__((constructor(101))) void prepareAddressSpace() {
    pc::reserveHighAddresses();
    pc::makeConstantDataWritable();
}

void runMain() {
    result = __real_main(argumentCount, arguments);
}
} // namespace

extern "C" int __wrap_main(int argc, char** argv) {
    argumentCount = argc;
    arguments = argv;
    try {
        const auto stack = pc::mapStack(8 * 1024 * 1024);
        pc::currentStack() = stack;
        getcontext(&gameContext);
        gameContext.uc_stack.ss_sp = reinterpret_cast<void*>(stack.low);
        gameContext.uc_stack.ss_size = stack.high - stack.low;
        gameContext.uc_link = &processContext;
        makecontext(&gameContext, runMain, 0);
        swapcontext(&processContext, &gameContext);
        return result;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "Dragon Quest IV: %s\n", error.what());
        return 1;
    }
}
