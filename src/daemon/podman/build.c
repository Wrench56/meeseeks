#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <archive.h>
#include <archive_entry.h>
#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/deptree.h"
#include "daemon/podman/api.h"
#include "daemon/podman/build.h"

static la_ssize_t tar_write_cb(
    struct archive* archive,
    void* userptr,
    const void* buf,
    size_t len
) {
    (void) archive;
    if (mem_cb((void*) buf, 1, len, userptr) != len) {
        return -1;
    }

    return (la_ssize_t) len;
}

/* FIXME: Using chdir() is not thread-safe */
static bool tar_dir(const char* dir, response_t* tar) {
    int saved_cwd = open(".", O_RDONLY | O_DIRECTORY);
    if (chdir(dir) != 0) {
        fprintf(stderr, "meeseeksd: Could not pack \"%s\"!\n", dir);
        close(saved_cwd);
        return false;
    }

    struct archive* out = archive_write_new();
    archive_write_set_format_ustar(out);
    archive_write_open(out, tar, NULL, tar_write_cb, NULL);

    struct archive* disk = archive_read_disk_new();
    archive_read_disk_open(disk, ".");

    char buf[8192];
    struct archive_entry* entry;
    while (archive_read_next_header(disk, &entry) == ARCHIVE_OK) {
        archive_read_disk_descend(disk);
        archive_write_header(out, entry);

        int fd = open(archive_entry_sourcepath(entry), O_RDONLY);
        if (fd >= 0) {
            ssize_t len;
            while ((len = read(fd, buf, sizeof(buf))) > 0) {
                archive_write_data(out, buf, len);
            }
            close(fd);
        }
    }

    fchdir(saved_cwd);
    close(saved_cwd);
    archive_read_free(disk);
    return archive_write_free(out) == ARCHIVE_OK;
}

static void print_build_log(void) {
    const char* json = resp_chunk.memory;
    size_t left = resp_chunk.size;
    yyjson_doc* doc;
    while (left > 0 &&
           (doc = yyjson_read(json, left, YYJSON_READ_STOP_WHEN_DONE))) {
        yyjson_val* out = yyjson_obj_get(yyjson_doc_get_root(doc), "stream");
        if (yyjson_is_str(out)) {
            fputs(yyjson_get_str(out), stderr);
        }

        json += yyjson_doc_get_read_size(doc);
        left -= yyjson_doc_get_read_size(doc);
        yyjson_doc_free(doc);
    }
}

static char* parse_build_result(const char* template) {
    static const size_t sha_prefix_len = sizeof("sha256:") - 1;

    char* sha = NULL;
    const char* json = resp_chunk.memory;
    size_t left = resp_chunk.size;
    yyjson_doc* doc;
    while (left > 0 &&
           (doc = yyjson_read(json, left, YYJSON_READ_STOP_WHEN_DONE))) {
        yyjson_val* root = yyjson_doc_get_root(doc);
        yyjson_val* error = yyjson_obj_get(root, "error");
        yyjson_val* id = yyjson_ptr_get(root, "/aux/ID");
        if (yyjson_is_str(error)) {
            print_build_log();
            fprintf(
                stderr,
                "meeseeksd: Building template \"%s\" failed: %s",
                template,
                yyjson_get_str(error)
            );
            yyjson_doc_free(doc);
            free(sha);
            return NULL;
        }

        /* {"aux":{"ID":"sha256:<sha>"}} is only sent for a finished image */
        if (yyjson_is_str(id) && yyjson_get_len(id) > sha_prefix_len) {
            free(sha);
            sha = strdup(yyjson_get_str(id) + sha_prefix_len);
        }

        json += yyjson_doc_get_read_size(doc);
        left -= yyjson_doc_get_read_size(doc);
        yyjson_doc_free(doc);
    }

    return sha;
}

char* podman_build(const char* template) {
    const char* containerfile = template_containerfile(template);
    if (containerfile == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Template \"%s\" has no Containerfile to build!\n",
            template
        );
        return NULL;
    }

    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), PODMAN_TEMPLATES_DIR "%s", template);

    response_t tar = { 0 };
    if (!tar_dir(dir, &tar)) {
        free(tar.memory);
        return NULL;
    }

    char endpoint[PATH_MAX];
    snprintf(
        endpoint,
        sizeof(endpoint),
        "build?t=localhost/%s&dockerfile=%s&forcerm=1",
        template,
        containerfile
    );

    struct curl_slist* headers = curl_slist_append(
        NULL,
        "Content-Type: application/x-tar"
    );
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, tar.memory);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t) tar.size);

    resp_reset();
    char* sha = podman_get_url(endpoint) ? parse_build_result(template) : NULL;
    if (sha == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Could not build template \"%s\"!\n",
            template
        );
    }

    /* Cleanup */
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, NULL);
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, NULL);
    curl_slist_free_all(headers);
    free(tar.memory);

    return sha;
}
