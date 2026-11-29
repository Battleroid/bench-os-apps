/* Included first into every Doom file (see CMakeLists.txt). On a desktop OS, exit() would end the
 * whole device; here it returns to the Doom task, which then stops cleanly. */
#pragma once
#include <stdlib.h>
#ifdef __cplusplus
extern "C" {
#endif
void doom_exit(int code) __attribute__((noreturn));
#ifdef __cplusplus
}
#endif
#define exit(code) doom_exit(code)
