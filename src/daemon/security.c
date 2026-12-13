/* glibc and musl hide syscall() in strict C mode */
#if defined(__linux__)
#define _DEFAULT_SOURCE
#endif

#include <stdio.h>

#if defined(__FreeBSD__)
#include <capsicum_helpers.h>
#include <sys/capsicum.h>
#elif defined(__linux__)
#include <errno.h>
#include <inttypes.h>
#include <linux/capability.h>
#include <linux/landlock.h>
#include <stdbool.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include "common/protocol.h"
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

/* Older kernel headers (e.g. Linux 6.12) lack FS_RESOLVE_UNIX... */
#ifndef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#define LANDLOCK_ACCESS_FS_RESOLVE_UNIX (1ULL << 16)
#endif

/*
 * Compatibility table for file system access rights.
 * See https://docs.kernel.org/userspace-api/landlock.html#filesystem-flags
 *
 * (The indices in this table are one lower than the ABI version)
 */
static const __u64 landlock_fs_access_rights[] = {
    /* v1 */
    (LANDLOCK_ACCESS_FS_MAKE_SYM << 1) - 1,
    /* v2 */
    (LANDLOCK_ACCESS_FS_REFER << 1) - 1,
    /* v3 */
    (LANDLOCK_ACCESS_FS_TRUNCATE << 1) - 1,
    /* v4 */
    (LANDLOCK_ACCESS_FS_TRUNCATE << 1) - 1,
    /* v5 */
    (LANDLOCK_ACCESS_FS_IOCTL_DEV << 1) - 1,
    /* v6 */
    (LANDLOCK_ACCESS_FS_IOCTL_DEV << 1) - 1,
    /* v7 */
    (LANDLOCK_ACCESS_FS_IOCTL_DEV << 1) - 1,
    /* v8 */
    (LANDLOCK_ACCESS_FS_IOCTL_DEV << 1) - 1,
    /* v9 */
    (LANDLOCK_ACCESS_FS_RESOLVE_UNIX << 1) - 1,
};

static bool drop_capabilities(void) {
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) < 0) {
        return false;
    }

    struct __user_cap_header_struct header = {
        .version = _LINUX_CAPABILITY_VERSION_3,
    };
    struct __user_cap_data_struct data[_LINUX_CAPABILITY_U32S_3] = {
        {
            .effective = 1U << CAP_CHOWN,
            .permitted = 1U << CAP_CHOWN,
        },
    };

    return syscall(SYS_capset, &header, data) == 0;
}

void enter_sandbox(void) {
    if (!drop_capabilities()) {
        fprintf(
            stderr,
            "meeseeksd: Could not drop capabilities (%s), running with "
            "them!\n",
            strerror(errno)
        );
    }

    int abi = syscall(
        SYS_landlock_create_ruleset,
        NULL,
        0,
        LANDLOCK_CREATE_RULESET_VERSION
    );

    if (abi < 0) {
        switch (errno) {
            case ENOSYS:
                fprintf(
                    stderr,
                    "meeseeksd: Landlock is unsupported for this kernel, "
                    "running "
                    "without sandboxing!\n"
                );
                return;
            case EOPNOTSUPP:
                fprintf(
                    stderr,
                    "meeseeksd: Landlock is disabled for this machine, running "
                    "without sandboxing!\n"
                );
                return;
            default:
                fprintf(
                    stderr,
                    "meeseeksd: Miscellaneous error during Landlock probing, "
                    "running without sandboxing !\n"
                );
                return;
        }
    }

    const int known = sizeof(landlock_fs_access_rights) /
        sizeof(landlock_fs_access_rights[0]);
    if (abi > known) {
        fprintf(
            stderr,
            "meeseeksd: Landlock ABI v%d isn't implemented yet, running with "
            "v%d's rights only!\n",
            abi,
            known
        );
        abi = known;
    }

    struct landlock_ruleset_attr attr = {
        .handled_access_fs = landlock_fs_access_rights[abi - 1],
    };

    if (abi >= 4) {
        attr.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP |
            LANDLOCK_ACCESS_NET_CONNECT_TCP;
    }

    if (abi >= 6) {
        attr.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET |
            LANDLOCK_SCOPE_SIGNAL;
    }

    int ruleset_fd = syscall(
        SYS_landlock_create_ruleset,
        &attr,
        sizeof(attr),
        0U
    );

    if (ruleset_fd < 0) {
        fprintf(
            stderr,
            "meeseeksd: Could not create a landlock ruleset, running without "
            "sandboxing!\n"
        );
        return;
    }

    struct landlock_path_beneath_attr rules[] = {
        {
            .allowed_access = LANDLOCK_ACCESS_FS_MAKE_DIR |
                LANDLOCK_ACCESS_FS_READ_DIR,
            .parent_fd = agent_dirfd,
        },
        {
            .allowed_access = LANDLOCK_ACCESS_FS_RESOLVE_UNIX &
                attr.handled_access_fs,
            .parent_fd = podman_sock_dirfd,
        },
    };
    for (size_t i = 0; i < sizeof(rules) / sizeof(rules[0]); i++) {
        if (rules[i].allowed_access != 0 &&
            syscall(
                SYS_landlock_add_rule,
                ruleset_fd,
                LANDLOCK_RULE_PATH_BENEATH,
                &rules[i],
                0
            ) < 0) {
            fprintf(
                stderr,
                "meeseeksd: Could not add the Landlock rule for rights "
                "0x%" PRIx64 " (%s), running without sandboxing!\n",
                (uint64_t) rules[i].allowed_access,
                strerror(errno)
            );
            close(ruleset_fd);
            return;
        }
    }

    if (syscall(SYS_landlock_restrict_self, ruleset_fd, 0) < 0) {
        fprintf(
            stderr,
            "meeseeksd: Could not enforce landlock ruleset, running "
            "without sandboxing!\n"
        );
    }

    close(ruleset_fd);
}

#else
#error "Your platform is unsupported!"
#endif
