#ifndef DAEMON_PODMAN_STATUS_H
#define DAEMON_PODMAN_STATUS_H

void podman_init(void);
void podman_fini(void);

char* podman_version(void);

#endif // DAEMON_PODMAN_STATUS_H
