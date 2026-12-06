#ifndef DAEMON_PODMAN_BUILD_H
#define DAEMON_PODMAN_BUILD_H

#include <pthread.h>
#include <stdbool.h>

#include "daemon/deptree.h"

typedef struct {
    pthread_t thread;
    bool threaded;
    const char* template;
    char* sha;
} podman_build_job_t;

char* podman_build(const char* template);

void podman_build_start(podman_build_job_t* job, const char* template);
char* podman_build_join(podman_build_job_t* job);
bool podman_build_level(const dep_level_t* level);

#endif // DAEMON_PODMAN_BUILD_H
