#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"
#include "daemon/podman/status.h"

static char* podman_ver = NULL;

void podman_init(void) {
    curl = curl_easy_init();
    if (curl == NULL) {
        fprintf(stderr, "meeseeksd: Could not initialize curl!\n");
        exit(1);
    }

    curl_easy_setopt(curl, CURLOPT_UNIX_SOCKET_PATH, PODMAN_SOCK);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, mem_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void*) &resp_chunk);

    url = curl_url();
    if (curl_url_set(url, CURLUPART_URL, PODMAN_BASEURL, 0)) {
        fprintf(stderr, "meeseeksd: Could not set Podman libcurl URL!\n");

        curl_url_cleanup(url);
        curl_easy_cleanup(curl);
        exit(1);
    }
}

void podman_fini(void) {
    curl_url_cleanup(url);
    curl_easy_cleanup(curl);
    resp_reset();
}

char* podman_version(void) {
    resp_reset();
    if (!podman_get_url("version")) {
        fprintf(stderr, "meeseeksd: Could not retrieve Podman version!\n");
        exit(1);
    }

    yyjson_doc* doc = yyjson_read(
        resp_chunk.memory,
        resp_chunk.size,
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
        yyjson_doc_free(doc);
        exit(1);
    }

    if (podman_ver != NULL) {
        free(podman_ver);
    }

    podman_ver = strdup(version);
    yyjson_doc_free(doc);
    if (podman_ver == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate memory!\n");
        exit(1);
    }

    return podman_ver;
}
