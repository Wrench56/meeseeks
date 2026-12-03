#define _POSIX_C_SOURCE 200809L

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman.h"

#define PODMAN_BASEURL "http://localhost/"

typedef struct {
    char* memory;
    size_t size;
} response_t;

static CURL* curl = NULL;
static CURLU* url = NULL;
static response_t resp_chunk = { 0 };

static char* podman_ver = NULL;

static size_t mem_cb(void* contents, size_t size, size_t nmemb, void* userptr) {
    const size_t realsize = size * nmemb;
    response_t* mem = (response_t*) userptr;

    /* yyjson's in-situ reader needs YYJSON_PADDING_SIZE zero bytes of tail */
    char* ptr = realloc(
        mem->memory,
        mem->size + realsize + YYJSON_PADDING_SIZE + 1
    );
    if (ptr == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate memory!\n");
        return 0;
    }

    mem->memory = ptr;
    __builtin_memcpy(&(mem->memory[mem->size]), contents, realsize);
    mem->size += realsize;
    __builtin_memset(&(mem->memory[mem->size]), 0, YYJSON_PADDING_SIZE + 1);

    return realsize;
}

static void resp_reset(void) {
    free(resp_chunk.memory);
    resp_chunk.memory = NULL;
    resp_chunk.size = 0;
}

static bool podman_get_url(char* get_url) {
    curl_url_set(url, CURLUPART_PATH, get_url, 0);
    curl_easy_setopt(curl, CURLOPT_CURLU, url);
    CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK) {
        fprintf(
            stderr,
            "meeseeksd: Could not reach Podman at " PODMAN_SOCK " (%s)!\n",
            curl_easy_strerror(result)
        );
        return false;
    }

    long response_code = 404;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
    if (response_code < 200 || response_code > 399) {
        fprintf(
            stderr,
            "meeseeksd: Invalid Podman API endpoint (" PODMAN_BASEURL "%s)!\n",
            get_url
        );
        return false;
    }

    return true;
}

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
