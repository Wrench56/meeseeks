#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cli/bridge.h"
#include "cli/cli.h"
#include "cli/ssh.h"
#include "common/protocol.h"

int main(int argc, char** argv) {
    bool ls = argc == 2 && strcmp(argv[1], "ls") == 0;
    bool templates = argc == 2 && strcmp(argv[1], "templates") == 0;
    bool create = argc == 4 && strcmp(argv[1], "create") == 0;
    bool rm = argc == 3 && strcmp(argv[1], "rm") == 0;
    bool attach = argc == 3 && strcmp(argv[1], "attach") == 0;
    if (!ls && !templates && !create && !rm && !attach) {
        fprintf(
            stderr,
            "usage: meeseeks ls\n"
            "       meeseeks templates\n"
            "       meeseeks create <template> <name>\n"
            "       meeseeks rm <name>\n"
            "       meeseeks attach <name>\n"
        );
        return 1;
    }

    const char* host = getenv("MEESEEKS_HOST");
    const char* user = getenv("MEESEEKS_USER");
    if (host == NULL) {
        fprintf(stderr, "Set MEESEEKS_HOST to the daemon's host!\n");
        return 1;
    }

    ssh_session session = ssh_connect_daemon(host, user);
    if (session == NULL) {
        fprintf(stderr, "Can't connect to %s!\n", host);
        return 1;
    }

    const char* target = MEESEEKS_SOCK_LINK;
    char agent[PATH_MAX];
    if (attach) {
        snprintf(
            agent,
            sizeof(agent),
            MEESEEKS_AGENT_LINK "/%s/agent.sock",
            argv[2]
        );
        target = agent;
    }

    int rc = 1;
    bridge_t bridge;
    ssh_channel channel = ssh_forward(session, target);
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
    } else if (rm) {
        rc = cli_rm(bridge_fd(&bridge), argv[2]);
    } else {
        rc = cli_attach(bridge_fd(&bridge));
    }
    bridge_destroy(&bridge);

disconnect:
    ssh_disconnect(session);
    ssh_free(session);
    return rc;
}
