#ifndef CLI_BRIDGE_H
#define CLI_BRIDGE_H

#include <libssh/libssh.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>

#define BRIDGE_SSH_TIMEOUT 5000

typedef struct {
    int fd[2];

    ssh_session session;
    ssh_channel channel;
    ssh_event event;

    ssh_connector tx;
    ssh_connector rx;

    pthread_t thread;
    atomic_bool running;
} bridge_t;

bool bridge_init(bridge_t* bridge, ssh_session session, ssh_channel channel);
int bridge_fd(const bridge_t* bridge);
void bridge_destroy(bridge_t* bridge);

#endif // CLI_BRIDGE_H
