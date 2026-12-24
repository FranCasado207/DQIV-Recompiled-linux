#pragma once
#include <cstddef>
#include <cstdint>

// What the Linux build has to arrange to look like a Win32 process to the game.
namespace pc {
struct StackBounds {
    std::uintptr_t low = 0, high = 0;
};

// The stack the game runs on now (the main one or a task's), for code that
// tells a pointer into it from a number.
StackBounds& currentStack();

// A stack with an inaccessible page below it.
StackBounds mapStack(std::size_t size);
void unmapStack(StackBounds stack);

// Keeps everything mapped from now on below 2 GB, as in a Win32 process: the
// game holds pointers in signed integers.
void reserveHighAddresses();

// The DS keeps read-only data in RAM and the game writes to some of it.
void makeConstantDataWritable();

// Whether the address is in the executable's data (constant or not).
bool isExecutableData(std::uintptr_t address);
} // namespace pc
