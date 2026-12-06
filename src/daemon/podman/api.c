#define _POSIX_C_SOURCE 200809L

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"

CURL* curl = NULL;
CURLU* url = NULL;
response_t resp_chunk = { 0 };

size_t mem_cb(void* contents, size_t size, size_t nmemb, void* userptr) {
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

void resp_reset(void) {
    free(resp_chunk.memory);
    resp_chunk.memory = NULL;
    resp_chunk.size = 0;
}

bool podman_get_url(char* get_url) {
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
            "meeseeksd: Podman API request " PODMAN_BASEURL "%s failed with "
            "%ld: %s\n",
            get_url,
            response_code,
            resp_chunk.memory != NULL ? resp_chunk.memory : ""
        );
        return false;
    }

    return true;
}
