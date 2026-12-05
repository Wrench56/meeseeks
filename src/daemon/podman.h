#ifndef DAEMON_PODMAN_H
#define DAEMON_PODMAN_H

#define PODMAN_SOCK "/var/run/podman/podman.sock"

void podman_init(void);
void podman_fini(void);

char* podman_version(void);
char* podman_build(const char* template);

#endif // DAEMON_PODMAN_H
