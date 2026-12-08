#ifndef DAEMON_PODMAN_API_H
#define DAEMON_PODMAN_API_H

#include <stdbool.h>
#include <stddef.h>

#include <curl/curl.h>

#define PODMAN_SOCK_DIR "/var/run/podman"
#define PODMAN_SOCK_NAME "podman.sock"
#define PODMAN_SOCK PODMAN_SOCK_DIR "/" PODMAN_SOCK_NAME
#define PODMAN_BASEURL "http://localhost/"

typedef struct {
    char* memory;
    size_t size;
} response_t;

typedef struct {
    CURL* curl;
    CURLU* url;
    response_t resp;
} podman_conn_t;

extern int podman_sock_dirfd;

size_t mem_cb(void* contents, size_t size, size_t nmemb, void* userptr);

bool conn_open(podman_conn_t* conn);
void conn_close(podman_conn_t* conn);
bool podman_request(podman_conn_t* conn, const char* path);

#endif // DAEMON_PODMAN_API_H
