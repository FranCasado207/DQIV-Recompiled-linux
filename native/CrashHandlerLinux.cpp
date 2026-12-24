// Crash reporting (CrashHandler.cpp's Linux counterpart): native faults and
// uncaught exceptions print a stack to the journal and show an error before
// the process ends.
#include <SDL3/SDL_messagebox.h>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <execinfo.h>
#include <stdexcept>
#include <ucontext.h>
#include <unistd.h>

namespace {
void trace() {
    void* frames[48];
    const int count = backtrace(frames, 48);
    std::fflush(stderr);
    backtrace_symbols_fd(frames, count, STDERR_FILENO);
}
} // namespace

namespace pc {
void printStack() {
    trace();
}
} // namespace pc

namespace {
// The DS divides in software: x / 0 gives x and x % 0 gives 0 (the
// runtime's _s32_div_f/_u32_div_f), and the game relies on it (a colour fade
// of zero frames). On x86 the division traps: the faulting div/idiv is
// finished the DS way and execution goes on. An overflowing INT_MIN / -1
// traps too and gives the same registers, the DS result.
bool divideLikeTheDs(greg_t* registers) {
    const auto* code = reinterpret_cast<const unsigned char*>(registers[REG_EIP]);
    unsigned length = 0;
    bool word = false;
    for (;; ++length) {
        const unsigned char prefix = code[length];
        if (prefix == 0x66) {
            word = true;
            continue;
        }
        if (prefix == 0x2e || prefix == 0x36 || prefix == 0x3e || prefix == 0x26 || prefix == 0x64 ||
            prefix == 0x65 || prefix == 0xf0 || prefix == 0xf2 || prefix == 0xf3) {
            continue;
        }
        break;
    }
    const unsigned char opcode = code[length++];
    if (opcode != 0xf6 && opcode != 0xf7) {
        return false;
    }
    const unsigned char modrm = code[length++];
    const unsigned reg = (modrm >> 3) & 7, mod = modrm >> 6, rm = modrm & 7;
    if (reg != 6 && reg != 7) {
        return false; // div, idiv
    }
    if (mod != 3) {
        if (rm == 4) {
            const unsigned char sib = code[length++];
            if (mod == 0 && (sib & 7) == 5) {
                length += 4;
            }
        }
        if (mod == 0 && rm == 5) {
            length += 4;
        }
        if (mod == 1) {
            length += 1;
        }
        if (mod == 2) {
            length += 4;
        }
    }
    if (opcode == 0xf6) {
        registers[REG_EAX] = (registers[REG_EAX] & 0xffff0000u) | (registers[REG_EAX] & 0xffu); // AL = AL, AH = 0
    } else if (word) {
        registers[REG_EDX] &= 0xffff0000u; // AX = AX, DX = 0
    } else {
        registers[REG_EDX] = 0; // EAX = EAX, EDX = 0
    }
    registers[REG_EIP] += length;
    return true;
}

void onFault(int signal, siginfo_t* info, void* data) {
    greg_t* registers = static_cast<ucontext_t*>(data)->uc_mcontext.gregs;
    void* where = reinterpret_cast<void*>(registers[REG_EIP]);
    if (signal == SIGFPE && info->si_code == FPE_INTDIV && divideLikeTheDs(registers)) {
        static void* reported[16]{};
        for (auto*& slot : reported) {
            if (slot == where) {
                break;
            }
            if (!slot) {
                slot = where;
                std::fprintf(stderr, "Division by zero at %p finished as on the DS\n", where);
                trace();
                break;
            }
        }
        return;
    }
    std::fprintf(stderr, "Native signal %d (%s) at %p, address %p\n", signal, strsignal(signal), where,
                 info->si_addr);
    trace();
    SDL_ShowSimpleMessageBox(
        SDL_MESSAGEBOX_ERROR, "Dragon Quest IV",
        "Dragon Quest IV a rencontre une erreur et doit se fermer.\nLe detail est dans journal.txt, a cote de la sauvegarde.",
        nullptr);
    _exit(4);
}

__attribute__((constructor(102))) void installCrashHandler() {
    // A stack of its own: the faulting one may be exhausted.
    static char handlerStack[256 * 1024];
    stack_t stack{};
    stack.ss_sp = handlerStack;
    stack.ss_size = sizeof(handlerStack);
    sigaltstack(&stack, nullptr);
    // backtrace loads its unwinder on first use, which a handler should not do.
    void* frame;
    backtrace(&frame, 1);
    struct sigaction action{};
    action.sa_sigaction = onFault;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&action.sa_mask);
    for (int signal : {SIGFPE, SIGSEGV, SIGBUS, SIGILL}) {
        sigaction(signal, &action, nullptr);
    }
    std::set_terminate([] {
        try {
            if (auto failure = std::current_exception()) {
                std::rethrow_exception(failure);
            }
        } catch (const std::exception& error) {
            std::fprintf(stderr, "Fatal native initialization: %s\n", error.what());
        } catch (...) {
            std::fprintf(stderr, "Fatal native initialization: unknown exception\n");
        }
        trace();
        _exit(3);
    });
}
} // namespace
