#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"
#include "daemon/podman/status.h"

void podman_init(void) {
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fprintf(stderr, "meeseeksd: Could not initialize curl!\n");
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
