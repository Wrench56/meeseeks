#include <sys/socket.h>
#include <unistd.h>

#include "bridge.h"

static void* bridge_worker(void* arg) {
    bridge_t* bridge = arg;

    while (atomic_load(&bridge->running) &&
           ssh_channel_is_open(bridge->channel)) {

        if (ssh_event_dopoll(bridge->event, BRIDGE_SSH_TIMEOUT) == SSH_ERROR) {
            break;
        }
    }

    shutdown(bridge->fd[1], SHUT_RDWR);
    atomic_store(&bridge->running, false);

    return NULL;
}

bool bridge_init(bridge_t* bridge, ssh_session session, ssh_channel channel) {
    bridge->session = session;
    bridge->channel = channel;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, bridge->fd) < 0) {
        return false;
    }

    bridge->event = ssh_event_new();
    bridge->tx = ssh_connector_new(session);
    bridge->rx = ssh_connector_new(session);

    /* Outgoing traffic */
    ssh_connector_set_in_fd(bridge->tx, bridge->fd[1]);
    ssh_connector_set_out_channel(bridge->tx, channel, SSH_CONNECTOR_STDINOUT);

    /* Incoming traffic */
    ssh_connector_set_in_channel(bridge->rx, channel, SSH_CONNECTOR_STDINOUT);
    ssh_connector_set_out_fd(bridge->rx, bridge->fd[1]);

    ssh_event_add_session(bridge->event, session);
    ssh_event_add_connector(bridge->event, bridge->tx);
    ssh_event_add_connector(bridge->event, bridge->rx);

    atomic_init(&bridge->running, true);
    if (pthread_create(&bridge->thread, NULL, bridge_worker, bridge) != 0) {
        return false;
    }

    return true;
}

int bridge_fd(const bridge_t* bridge) {
    return bridge->fd[0];
}

void bridge_destroy(bridge_t* bridge) {
    atomic_store(&bridge->running, false);

    shutdown(bridge->fd[0], SHUT_RDWR);
    pthread_join(bridge->thread, NULL);

    ssh_event_remove_connector(bridge->event, bridge->tx);
    ssh_event_remove_connector(bridge->event, bridge->rx);
    ssh_event_remove_session(bridge->event, bridge->session);

    ssh_connector_free(bridge->tx);
    ssh_connector_free(bridge->rx);
    ssh_event_free(bridge->event);

    close(bridge->fd[0]);
    close(bridge->fd[1]);
}
