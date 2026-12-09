#include "cli/security.h"

#if !defined(NDEBUG)

/* While debug is enabled, disable all security features! */

void enter_critical_section(void) {
}

void exit_critical_section(void) {
}

#elif defined(__FreeBSD__)
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procctl.h>

/* While set to 0, no debugger can attach and a crash dumps no core */
static int set_traceable(int traceable) {
    int mode = traceable ? PROC_TRACE_CTL_ENABLE : PROC_TRACE_CTL_DISABLE;
    return procctl(P_PID, 0, PROC_TRACE_CTL, &mode);
}

void enter_critical_section(void) {
#if !defined(MEESEEKS_DISABLE_LOCK_MEMORY)
    /*
     * Keeps the login's secrets out of swap. This applies to both the
     * stack and the heap, including third-party libraries.
     *
     * This locks about 23MiB, so make sure your user's memorylocked limit is
     * about 32MiB.
     */
    if (mlockall(MCL_CURRENT | MCL_FUTURE) < 0) {
        fprintf(
            stderr,
            "meeseeks: Could not lock memory for the login: %s!\n",
            strerror(errno)
        );
        exit(1);
    }
#endif

    if (set_traceable(0) < 0) {
        fprintf(
            stderr,
            "meeseeks: Could not stop debuggers from attaching to the login: "
            "%s!\n",
            strerror(errno)
        );
        exit(1);
    }
}

void exit_critical_section(void) {
#if !defined(MEESEEKS_DISABLE_LOCK_MEMORY)
    munlockall();
#endif

    set_traceable(1);
}

#elif defined(__linux__)

void enter_critical_section(void) {
}

void exit_critical_section(void) {
}

#else
#error "Your platform is unsupported!"
#endif
