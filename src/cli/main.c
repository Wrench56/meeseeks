#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "cli/bridge.h"
#include "cli/cli.h"
#include "common/comm/protocol.h"
#include "common/comm/ssh.h"

#define DAEMON_HOST "host"
#define DAEMON_USER "user"

int main(int argc, char** argv) {
    bool ls = argc == 2 && strcmp(argv[1], "ls") == 0;
    bool templates = argc == 2 && strcmp(argv[1], "templates") == 0;
    bool create = argc == 4 && strcmp(argv[1], "create") == 0;
    bool rm = argc == 3 && strcmp(argv[1], "rm") == 0;
    if (!ls && !templates && !create && !rm) {
        fprintf(
            stderr,
            "usage: meeseeks ls\n"
            "       meeseeks templates\n"
            "       meeseeks create <template> <name>\n"
            "       meeseeks rm <name>\n"
        );
        return 1;
    }

    ssh_session session = ssh_connect_daemon(DAEMON_HOST, DAEMON_USER);
    if (session == NULL) {
        fprintf(stderr, "Can't connect to %s@%s!\n", DAEMON_USER, DAEMON_HOST);
        return 1;
    }

    int rc = 1;
    bridge_t bridge;
    ssh_channel channel = ssh_forward(session, MEESEEKS_SOCK_LINK);
    if (channel == NULL) {
        fprintf(stderr, "Can't reach the daemon: %s\n", ssh_get_error(session));
        goto disconnect;
    }

    if (!bridge_init(&bridge, session, channel)) {
        fprintf(stderr, "Can't set up the bridge!\n");
        ssh_channel_free(channel);
        goto disconnect;
    }

    if (ls) {
        rc = cli_ls(bridge_fd(&bridge));
    } else if (templates) {
        rc = cli_templates(bridge_fd(&bridge));
    } else if (create) {
        rc = cli_create(bridge_fd(&bridge), argv[2], argv[3]);
    } else {
        rc = cli_rm(bridge_fd(&bridge), argv[2]);
    }
    bridge_destroy(&bridge);

disconnect:
    ssh_disconnect(session);
    ssh_free(session);
    return rc;
}
