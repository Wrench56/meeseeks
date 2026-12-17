/*
 * glibc and musl hide getpass(), explicit_bzero(), 
 * and RTLD_NEXT (before glibc 2.36).
 */
#if defined(__linux__)
#define _GNU_SOURCE
#endif

#include <dlfcn.h>
#include <fcntl.h>
#include <libssh/callbacks.h>
#include <libssh/libssh.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "cli/security.h"

#define TAILSCALE_BANNER "SSH-2.0-Tailscale"

typedef int (*version_fn)(ssh_session session);

typedef enum {
    AUTH_NONE = 0,
    AUTH_PUBKEY = 1,

    /* Keep this the last element! */
    AUTH_INVALID = 2,
} auth_method_t;

static __attribute__((zero_call_used_regs("all"))) __attribute__((noinline)) int
ask_passphrase(
    const char* prompt,
    char* buf,
    size_t len,
    int echo,
    int verify,
    void* userdata
) {
    (void) echo;
    (void) verify;
    (void) userdata;

    /* getpass() would read stdin by default */
    int tty = open("/dev/tty", O_RDWR | O_CLOEXEC);
    if (tty < 0) {
        return -1;
    }
    close(tty);

    char* pass = getpass(prompt);
    if (pass == NULL || pass[0] == '\0') {
        return -1;
    }

    size_t pass_len = strlen(pass);
    int rc = pass_len < len ? 0 : -1;
    if (rc == 0) {
#if __has_builtin(__builtin___memcpy_chk)
        /*
         * This particular case, FORTIFY_SOURCE can't check
         * the length as it does not see the size of libssh's buffer.
         */
        __builtin___memcpy_chk(buf, pass, pass_len + 1, len);
#else
        memcpy(buf, pass, pass_len + 1);
#endif
    }

    explicit_bzero(pass, pass_len);
    return rc;
}

static struct ssh_callbacks_struct callbacks = {
    .auth_function = ask_passphrase,
};

/*
 * This is a hack!
 *
 * libssh refuses Unix socket forwarding unless
 * the server's banner says OpenSSH (originally, only OpenSSH
 * implemented Unix socket forwarding, however recently Tailscale (>= 1.98)
 * implemented it too, leading to an outdated libssh convention).
 *
 * The solution is to override ssh_get_openssh_version() to return
 * a valid version of OpenSSH whenever we are connected to a valid
 * Tailscale server. If we are not, we just resolve the original
 * ssh_get_openssh_version() symbol and forward its result.
 *
 * Patch: https://archive.libssh.org/libssh/2026-11/0000000.html
 * Until they merge my patch, this remains...
 */
int ssh_get_openssh_version(ssh_session session) {
    const char* banner = ssh_get_serverbanner(session);
    if (banner != NULL && strcmp(banner, TAILSCALE_BANNER) == 0) {
        return SSH_VERSION_INT(9, 0, 0);
    }

    /* RTLD_NEXT skips this definition and finds libssh's. */
    version_fn libssh_version = (version_fn)
        dlsym(RTLD_NEXT, "ssh_get_openssh_version");

    if (libssh_version == NULL) {
        return 0;
    }

    return libssh_version(session);
}

ssh_session ssh_connect_daemon(const char* host, const char* user) {
    ssh_session session = ssh_new();
    if (session == NULL) {
        return NULL;
    }

    ssh_callbacks_init(&callbacks);
    ssh_set_callbacks(session, &callbacks);

    int err = ssh_options_set(session, SSH_OPTIONS_HOST, host);

    /* The SSH client can automatically add a user based on its config! */
    if (user != NULL) {
        err |= ssh_options_set(session, SSH_OPTIONS_USER, user);
    }

    if (err) {
        goto fail;
    }

    if (ssh_connect(session) != SSH_OK) {
        fprintf(stderr, "meeseeks: %s\n", ssh_get_error(session));
        goto fail;
    }

    /* libssh leaves checking the host key to us */
    if (ssh_session_is_known_server(session) != SSH_KNOWN_HOSTS_OK) {
        fprintf(
            stderr,
            "meeseeks: The host key of %s is unknown or has changed! Connect "
            "once with ssh to check it!\n",
            host
        );
        goto fail;
    }

    int rc = SSH_AUTH_ERROR;
    auth_method_t method = AUTH_NONE;
    for (;;) {
        switch (method) {
            case AUTH_NONE:
                rc = ssh_userauth_none(session, NULL);
                break;
            case AUTH_PUBKEY:
                enter_critical_section();
                rc = ssh_userauth_publickey_auto(session, NULL, NULL);
                exit_critical_section();
                break;
            case AUTH_INVALID:
                fprintf(
                    stderr,
                    "Can't find appropriate SSH authentication method!\n"
                );
                goto fail;
        }

        if (rc == SSH_AUTH_SUCCESS) {
            break;
        }

        ++method;
    }

    return session;

fail:
    ssh_disconnect(session);
    ssh_free(session);
    return NULL;
}

ssh_channel ssh_forward(ssh_session session, const char* usock_path) {
    ssh_channel channel = ssh_channel_new(session);
    if (channel == NULL) {
        return NULL;
    }

    if (ssh_channel_open_forward_unix(channel, usock_path, "localhost", 0) !=
        SSH_OK) {
        ssh_channel_free(channel);
        return NULL;
    }

    return channel;
}
