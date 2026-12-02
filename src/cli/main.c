#include <stdio.h>
#include <sys/nv.h>

#include "cli/bridge.h"
#include "common/comm/protocol.h"
#include "common/comm/ssh.h"

#define DAEMON_HOST "host"
#define DAEMON_USER "user"

static int request(int fd) {
    nvlist_t* req = nvlist_create(0);
    nvlist_add_number(req, "cmd", MSG_ACQUIRE_LEASE);

    nvlist_t* res = nvlist_xfer(fd, req, 0);
    if (res == NULL) {
        fprintf(stderr, "No response from the daemon!\n");
        return 1;
    }

    /* TODO: Process response. */
    int err = nvlist_get_number(res, "error");
    printf("Error %i\n", err);

    nvlist_destroy(res);
    return 0;
}

int main(void) {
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

    rc = request(bridge_fd(&bridge));
    bridge_destroy(&bridge);

disconnect:
    ssh_disconnect(session);
    ssh_free(session);
    return rc;
}
