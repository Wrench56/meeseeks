#ifndef DAEMON_PODMAN_RUN_H
#define DAEMON_PODMAN_RUN_H

#include <stdbool.h>
#include <sys/types.h>

#define PODMAN_TEMPLATE_LABEL "meeseeks.template"

#define PODMAN_AGENT_USER "meeseeksagent"

extern uid_t podman_agent_uid;
extern gid_t podman_agent_gid;
extern int agent_dirfd;

char* podman_run(const char* template, const char* name);
bool podman_start_all(void);
bool podman_rm(const char* name);

#endif // DAEMON_PODMAN_RUN_H
