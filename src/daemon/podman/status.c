#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"
#include "daemon/podman/run.h"
#include "daemon/podman/status.h"

uid_t podman_agent_uid;
gid_t podman_agent_gid;
int podman_sock_dirfd = -1;

void podman_init(void) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "meeseeksd: Could not initialize curl!\n");
        exit(1);
    }

    const struct passwd* pw = getpwnam(PODMAN_AGENT_USER);
    if (pw == NULL) {
        fprintf(
            stderr,
            "meeseeksd: User " PODMAN_AGENT_USER " doesn't exist!\n"
        );
        exit(1);
    }

    podman_agent_uid = pw->pw_uid;
    podman_agent_gid = pw->pw_gid;

    podman_sock_dirfd = open(
        PODMAN_SOCK_DIR,
        O_RDONLY | O_DIRECTORY | O_CLOEXEC
    );
    if (podman_sock_dirfd < 0) {
        fprintf(
            stderr,
            "meeseeksd: %s: %s\n",
            PODMAN_SOCK_DIR,
            strerror(errno)
        );
        exit(1);
    }
}

void podman_fini(void) {
    curl_global_cleanup();
}

char* podman_version(void) {
    podman_conn_t conn;
    if (!conn_open(&conn) || !podman_request(&conn, "version")) {
        fprintf(stderr, "meeseeksd: Could not retrieve Podman version!\n");
        exit(1);
    }

    yyjson_doc* doc = yyjson_read(
        conn.resp.memory,
        conn.resp.size,
        YYJSON_READ_INSITU
    );
    if (doc == NULL) {
        fprintf(stderr, "meeseeksd: Could not parse Podman version!\n");
        exit(1);
    }

    const char* version = yyjson_get_str(
        yyjson_doc_ptr_get(doc, "/Components/0/Version")
    );
    if (version == NULL) {
        fprintf(stderr, "meeseeksd: Podman did not report a version!\n");
        exit(1);
    }

    char* version_heap = strdup(version);
    yyjson_doc_free(doc);
    conn_close(&conn);
    if (version_heap == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate memory!\n");
        exit(1);
    }

    return version_heap;
}
