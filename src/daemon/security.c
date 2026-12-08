#include <stdio.h>

#if defined(__FreeBSD__)
#include <capsicum_helpers.h>
#include <sys/capsicum.h>
#endif

#include "common/comm/protocol.h"
#include "daemon/podman/api.h"
#include "daemon/podman/run.h"
#include "daemon/security.h"

#if defined(__FreeBSD__)

void enter_sandbox(void) {
    /* So strerror() doesn't look up translations once sandboxed */
    caph_cache_catpages();

    /* Some libcurl features need timezone data */
    caph_cache_tzdata();

    cap_rights_t rights;
    cap_rights_init(&rights, CAP_LOOKUP, CAP_MKDIRAT, CAP_FCHOWNAT);
    if (caph_rights_limit(agent_dirfd, &rights) < 0) {
        fprintf(
            stderr,
            "meeseeksd: Could not limit %s capabilities, running without "
            "restricting it!\n",
            MEESEEKS_AGENT_DIR
        );
    }

    cap_rights_init(&rights, CAP_CONNECTAT);
    if (caph_rights_limit(podman_sock_dirfd, &rights) < 0) {
        fprintf(
            stderr,
            "meeseeksd: Could not limit %s capabilities, running without "
            "restricting it!\n",
            PODMAN_SOCK_DIR
        );
    }

    if (cap_enter() < 0) {
        fprintf(
            stderr,
            "meeseeksd: Capsicum is unsupported, running without "
            "sandboxing!\n"
        );
    }
}

#elif defined(__linux__)

void enter_sandbox(void) {
}

#else
#error "Your platform is unsupported!"
#endif
