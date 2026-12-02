#include <libssh/libssh.h>
#include <stdio.h>

typedef enum {
    AUTH_NONE = 0,
    AUTH_PUBKEY = 1,

    /* Keep this the last element! */
    AUTH_INVALID = 2,
} auth_method_t;

ssh_session ssh_connect_daemon(const char* host, const char* user) {
    ssh_session session = ssh_new();
    if (session == NULL) {
        return NULL;
    }

    int err = ssh_options_set(session, SSH_OPTIONS_HOST, host);
    err |= ssh_options_set(session, SSH_OPTIONS_USER, user);
    if (err) {
        goto fail;
    }

    if (ssh_connect(session) != SSH_OK) {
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
                rc = ssh_userauth_publickey_auto(session, NULL, NULL);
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
