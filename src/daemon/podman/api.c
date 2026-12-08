#if defined(__FreeBSD__)
/* _POSIX_C_SOURCE would hide connectat() and SOCK_CLOEXEC */
#elif defined(__linux__)
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"

#if defined(__FreeBSD__)
static curl_socket_t open_podman_sock(
    void* clientp,
    curlsocktype purpose,
    struct curl_sockaddr* address
) {
    (void) clientp;
    (void) purpose;
    (void) address;

    struct sockaddr_un addr = {
        .sun_family = AF_UNIX,
        .sun_path = PODMAN_SOCK_NAME,
    };
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return CURL_SOCKET_BAD;
    }

    if (connectat(
            podman_sock_dirfd,
            fd,
            (struct sockaddr*) &addr,
            sizeof(addr)
        ) < 0) {
        close(fd);
        return CURL_SOCKET_BAD;
    }

    return fd;
}

static int podman_sock_connected(
    void* clientp,
    curl_socket_t fd,
    curlsocktype purpose
) {
    (void) clientp;
    (void) fd;
    (void) purpose;
    return CURL_SOCKOPT_ALREADY_CONNECTED;
}
#endif // FreeBSD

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

void conn_close(podman_conn_t* conn) {
    curl_url_cleanup(conn->url);
    curl_easy_cleanup(conn->curl);
    free(conn->resp.memory);
}

bool conn_open(podman_conn_t* conn) {
    *conn = (podman_conn_t) { .curl = curl_easy_init(), .url = curl_url() };
    if (conn->curl == NULL || conn->url == NULL ||
        curl_url_set(conn->url, CURLUPART_URL, PODMAN_BASEURL, 0) !=
            CURLUE_OK) {
        fprintf(stderr, "meeseeksd: Could not set up a Podman connection!\n");
        conn_close(conn);
        return false;
    }

    curl_easy_setopt(conn->curl, CURLOPT_UNIX_SOCKET_PATH, PODMAN_SOCK);
#if defined(__FreeBSD__)
    curl_easy_setopt(conn->curl, CURLOPT_OPENSOCKETFUNCTION, open_podman_sock);
    curl_easy_setopt(
        conn->curl,
        CURLOPT_SOCKOPTFUNCTION,
        podman_sock_connected
    );
#endif // FreeBSD
    curl_easy_setopt(conn->curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(conn->curl, CURLOPT_WRITEFUNCTION, mem_cb);
    curl_easy_setopt(conn->curl, CURLOPT_WRITEDATA, (void*) &conn->resp);
    return true;
}

bool podman_request(podman_conn_t* conn, const char* path) {
    free(conn->resp.memory);
    conn->resp = (response_t) { 0 };

    curl_url_set(conn->url, CURLUPART_PATH, path, 0);
    curl_easy_setopt(conn->curl, CURLOPT_CURLU, conn->url);
    CURLcode result = curl_easy_perform(conn->curl);
    if (result != CURLE_OK) {
        fprintf(
            stderr,
            "meeseeksd: Could not reach Podman at " PODMAN_SOCK " (%s)!\n",
            curl_easy_strerror(result)
        );
        return false;
    }

    long response_code = 404;
    curl_easy_getinfo(conn->curl, CURLINFO_RESPONSE_CODE, &response_code);
    if (response_code < 200 || response_code > 399) {
        fprintf(
            stderr,
            "meeseeksd: Podman API request " PODMAN_BASEURL "%s failed with "
            "%ld: %s\n",
            path,
            response_code,
            conn->resp.memory != NULL ? conn->resp.memory : ""
        );
        return false;
    }

    return true;
}
