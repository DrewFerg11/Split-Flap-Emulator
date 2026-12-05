#include <stdio.h>

/*
 * Toolchain smoke target: proves the container's compiler can build and run a
 * C executable, and that its output reaches the caller. It is replaced by the
 * real C core once that lands (implementation plan P2).
 */
int main(void) {
    printf("hello, split-flap emulator\n");
    return 0;
}
