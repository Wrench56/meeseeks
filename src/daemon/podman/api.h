#ifndef DAEMON_PODMAN_API_H
#define DAEMON_PODMAN_API_H

#include <stdbool.h>
#include <stddef.h>

#include <curl/curl.h>

#define PODMAN_SOCK "/var/run/podman/podman.sock"
#define PODMAN_BASEURL "http://localhost/"

typedef struct {
    char* memory;
    size_t size;
} response_t;

extern CURL* curl;
extern CURLU* url;
extern response_t resp_chunk;

size_t mem_cb(void* contents, size_t size, size_t nmemb, void* userptr);
void resp_reset(void);
bool podman_get_url(char* get_url);

#endif // DAEMON_PODMAN_API_H
