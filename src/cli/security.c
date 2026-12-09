/* glibc and musl hide mlockall() in strict C mode */
#if defined(__linux__)
#define _DEFAULT_SOURCE
#endif

#include "cli/security.h"

#if !defined(NDEBUG)

/* While debug is enabled, disable all security features! */

void enter_critical_section(void) {
}

void exit_critical_section(void) {
}

#else

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

#if defined(__FreeBSD__)
#include <sys/procctl.h>

/* While set to 0, no debugger can attach and a crash dumps no core */
static int set_traceable(int traceable) {
    int mode = traceable ? PROC_TRACE_CTL_ENABLE : PROC_TRACE_CTL_DISABLE;
    return procctl(P_PID, 0, PROC_TRACE_CTL, &mode);
}

#elif defined(__linux__)
#include <sys/prctl.h>

/* Fuck Linux and its procfs */
static int is_traced(void) {
    FILE* status = fopen("/proc/self/status", "r");
    if (status == NULL) {
        return -1;
    }

    int traced = 0;
    char line[256];
    while (fgets(line, sizeof(line), status) != NULL) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            traced = atoi(line + 10) != 0;
            break;
        }
    }

    fclose(status);
    return traced;
}

/*
 * While set to 0, no debugger can attach and a crash dumps no core.
 *
 * Unlike FreeBSD, Linux is stupid and it does not refuse if one is attached
 * already, so we need to play procfs string parsing in C to ensure no one is
 * attached... Why?!
 */
static int set_traceable(int traceable) {
    if (prctl(PR_SET_DUMPABLE, traceable ? 1 : 0, 0, 0, 0) < 0) {
        return -1;
    }

    if (!traceable) {
        int traced = is_traced();
        if (traced != 0) {
            errno = traced < 0 ? errno : EBUSY;
            return -1;
        }
    }

    return 0;
}

#else
#error "Your platform is unsupported!"
#endif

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

#endif // NDEBUG
