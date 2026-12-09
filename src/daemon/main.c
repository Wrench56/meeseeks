#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/dnv.h>
#include <sys/nv.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "common/protocol.h"
#include "daemon/deptree.h"
#include "daemon/podman/podman.h"
#include "daemon/security.h"

/* The templates from the last scan */
static dep_level_t* levels = NULL;

int agent_dirfd = -1;

static int listen_socket(void) {
    struct group* group = getgrnam(MEESEEKS_GROUP);
    if (group == NULL) {
        fprintf(stderr, "meeseeksd: group %s doesn't exist\n", MEESEEKS_GROUP);
        exit(1);
    }

    struct sockaddr_un addr = {
        .sun_family = AF_UNIX,
        .sun_path = MEESEEKS_SOCK_PATH,
    };

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        fprintf(stderr, "meeseeksd: socket: %s\n", strerror(errno));
        exit(1);
    }

    mode_t omask = umask(0117);
    unlink(MEESEEKS_SOCK_PATH);
    int bound = bind(fd, (struct sockaddr*) &addr, sizeof(addr));
    umask(omask);
    if (bound < 0) {
        fprintf(
            stderr,
            "meeseeksd: bind %s: %s\n",
            MEESEEKS_SOCK_PATH,
            strerror(errno)
        );
        exit(1);
    }

    if (chown(MEESEEKS_SOCK_PATH, (uid_t) -1, group->gr_gid) < 0) {
        fprintf(
            stderr,
            "meeseeksd: chown %s: %s\n",
            MEESEEKS_SOCK_PATH,
            strerror(errno)
        );
        exit(1);
    }

    if (listen(fd, SOMAXCONN) < 0) {
        fprintf(stderr, "meeseeksd: listen: %s\n", strerror(errno));
        exit(1);
    }

    return fd;
}

static void link_socket(void) {
    mkdir(MEESEEKS_AGENT_DIR, 0755);

    /* Capsicum needs all the fd-s opened before the lock. */
    agent_dirfd = open(MEESEEKS_AGENT_DIR, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (agent_dirfd < 0) {
        fprintf(
            stderr,
            "meeseeksd: %s: %s\n",
            MEESEEKS_AGENT_DIR,
            strerror(errno)
        );
        exit(1);
    }

    unlink(MEESEEKS_AGENT_LINK);
    unlink(MEESEEKS_SOCK_LINK);
    if (symlink(MEESEEKS_AGENT_DIR, MEESEEKS_AGENT_LINK) < 0 ||
        symlink(MEESEEKS_SOCK_PATH, MEESEEKS_SOCK_LINK) < 0) {
        fprintf(stderr, "meeseeksd: symlink: %s\n", strerror(errno));
        exit(1);
    }
}

/* Only meeseeksd templates */
static bool is_template(const char* name) {
    for (size_t lvl = 0; levels[lvl].count != 0; lvl++) {
        for (size_t i = 0; i < levels[lvl].count; i++) {
            if (strcmp(levels[lvl].nodes[i]->name, name) == 0) {
                return true;
            }
        }
    }

    return false;
}

static nvlist_t* handle(const nvlist_t* req) {
    nvlist_t* res = nvlist_create(0);

    /* TODO: Add stuff... */
    switch (dnvlist_get_number(req, "cmd", MSG_INVALID)) {
        case MSG_ACQUIRE_LEASE:
        case MSG_RELEASE_LEASE:
            nvlist_add_number(res, "error", ENOSYS);
            break;
        case MSG_LS_TEMPLATES:
            {
                nvlist_t* templates = nvlist_create(0);
                for (size_t lvl = 0; levels[lvl].count != 0; lvl++) {
                    for (size_t i = 0; i < levels[lvl].count; i++) {
                        const dep_node_t* t = levels[lvl].nodes[i];
                        nvlist_add_string(
                            templates,
                            t->name,
                            t->depends_on != NULL ? t->depends_on : ""
                        );
                    }
                }

                nvlist_add_number(res, "error", 0);
                nvlist_move_nvlist(res, "templates", templates);
                break;
            }
        case MSG_LS:
            {
                nvlist_t* containers = podman_ls();
                if (containers == NULL) {
                    nvlist_add_number(res, "error", EIO);
                    break;
                }

                nvlist_add_number(res, "error", 0);
                nvlist_move_nvlist(res, "containers", containers);
                break;
            }
        case MSG_CREATE:
            {
                const char* template = dnvlist_get_string(
                    req,
                    "template",
                    NULL
                );
                const char* name = dnvlist_get_string(req, "name", NULL);
                char* id = NULL;
                if (template != NULL && name != NULL && is_template(template)) {
                    id = podman_run(template, name);
                }

                nvlist_add_number(res, "error", id != NULL ? 0 : EINVAL);
                free(id);
                break;
            }
        case MSG_RM:
            {
                const char* name = dnvlist_get_string(req, "name", NULL);
                if (name == NULL) {
                    nvlist_add_number(res, "error", EINVAL);
                } else if (!podman_rm(name)) {
                    nvlist_add_number(res, "error", ENOENT);
                } else {
                    nvlist_add_number(res, "error", 0);
                }
                break;
            }
        default:
            nvlist_add_number(res, "error", EINVAL);
    }

    return res;
}

int main(void) {
    /* Don't kill the daemon on broken pipe */
    signal(SIGPIPE, SIG_IGN);
    podman_init();

    char* version = podman_version();
    printf("meeseeksd: Podman version: %s\n", version);
    fflush(stdout);
    free(version);

    levels = build_dep_tree(levels);
    bool all_built = true;
    for (size_t lvl = 0; levels[lvl].count != 0; lvl++) {
        all_built &= podman_build_level(&levels[lvl]);
    }

    if (all_built) {
        printf("meeseeksd: All templates built!\n");
    } else {
        fprintf(stderr, "meeseeksd: Some templates failed to build!\n");
    }
    fflush(stdout);

    if (!podman_start_all()) {
        fprintf(stderr, "meeseeksd: Some containers failed to start!\n");
    }

    link_socket();
    int lsock = listen_socket();

    enter_sandbox();
    for (;;) {
        int client = accept(lsock, NULL, NULL);
        if (client < 0) {
            fprintf(stderr, "meeseeksd: accept: %s\n", strerror(errno));
            continue;
        }

        nvlist_t* req;
        while ((req = nvlist_recv(client, 0)) != NULL) {
            nvlist_t* res = handle(req);
            nvlist_destroy(req);

            int rc = nvlist_send(client, res);
            nvlist_destroy(res);
            if (rc < 0) {
                break;
            }
        }

        close(client);
    }
}
