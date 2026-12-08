#define _POSIX_C_SOURCE 200809L

#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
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
#include "daemon/podman/run.h"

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

static bool tar_dir(const char* dir, response_t* tar) {
    struct archive* disk = archive_read_disk_new();
    if (archive_read_disk_open(disk, dir) != ARCHIVE_OK) {
        fprintf(stderr, "meeseeksd: Could not pack \"%s\"!\n", dir);
        archive_read_free(disk);
        return false;
    }

    struct archive* out = archive_write_new();
    archive_write_set_format_ustar(out);
    archive_write_open(out, tar, NULL, tar_write_cb, NULL);

    const size_t prefix_len = strlen(dir) + 1;
    char rel_path[PATH_MAX];
    char buf[8192];
    struct archive_entry* entry;
    while (archive_read_next_header(disk, &entry) == ARCHIVE_OK) {
        archive_read_disk_descend(disk);

        const char* path = archive_entry_pathname(entry);
        if (strlen(path) < prefix_len) {
            /* Skip yourself */
            continue;
        }

        snprintf(rel_path, sizeof(rel_path), "%s", path + prefix_len);
        archive_entry_set_pathname(entry, rel_path);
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

    archive_read_free(disk);
    return archive_write_free(out) == ARCHIVE_OK;
}

static void print_build_log(const response_t* resp) {
    const char* json = resp->memory;
    size_t left = resp->size;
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

static char* parse_build_result(const char* template, const response_t* resp) {
    static const size_t sha_prefix_len = sizeof("sha256:") - 1;

    char* sha = NULL;
    const char* json = resp->memory;
    size_t left = resp->size;
    yyjson_doc* doc;
    while (left > 0 &&
           (doc = yyjson_read(json, left, YYJSON_READ_STOP_WHEN_DONE))) {
        yyjson_val* root = yyjson_doc_get_root(doc);
        yyjson_val* error = yyjson_obj_get(root, "error");
        yyjson_val* id = yyjson_ptr_get(root, "/aux/ID");
        if (yyjson_is_str(error)) {
            /* Keep one build's log together while others print too */
            flockfile(stderr);
            print_build_log(resp);
            fprintf(
                stderr,
                "meeseeksd: Building template \"%s\" failed: %s",
                template,
                yyjson_get_str(error)
            );
            funlockfile(stderr);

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
    podman_conn_t conn;
    if (!tar_dir(dir, &tar) || !conn_open(&conn)) {
        free(tar.memory);
        return NULL;
    }

    char buildargs[64];
    snprintf(
        buildargs,
        sizeof(buildargs),
        "{\"AGENT_UID\":\"%u\",\"AGENT_GID\":\"%u\"}",
        podman_agent_uid,
        podman_agent_gid
    );
    char* escaped = curl_easy_escape(conn.curl, buildargs, 0);

    /*
     * FIXME: Drop networkmode=host once Podman is patched!
     *
     * Every RUN step is a container too...
     * Due to the bug described in podman_run(), we have to force
     * host network mode.
     */
    char endpoint[PATH_MAX];
    snprintf(
        endpoint,
        sizeof(endpoint),
        "build?t=localhost/%s&dockerfile=%s&forcerm=1&networkmode=host"
        "&nohosts=1&buildargs=%s",
        template,
        containerfile,
        escaped
    );
    curl_free(escaped);

    struct curl_slist* headers = curl_slist_append(
        NULL,
        "Content-Type: application/x-tar"
    );
    curl_easy_setopt(conn.curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, tar.memory);
    curl_easy_setopt(
        conn.curl,
        CURLOPT_POSTFIELDSIZE_LARGE,
        (curl_off_t) tar.size
    );

    char* sha = podman_request(&conn, endpoint)
        ? parse_build_result(template, &conn.resp)
        : NULL;
    if (sha == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Could not build template \"%s\"!\n",
            template
        );
    }

    conn_close(&conn);
    curl_slist_free_all(headers);
    free(tar.memory);

    return sha;
}

static void* build_thread(void* arg) {
    podman_build_job_t* job = arg;
    job->sha = podman_build(job->template);
    return NULL;
}

void podman_build_start(podman_build_job_t* job, const char* template) {
    job->template = template;
    job->sha = NULL;
    job->threaded = pthread_create(&job->thread, NULL, build_thread, job) == 0;
    if (!job->threaded) {
        build_thread(job);
    }

    printf("meeseeksd: Building \"%s\" template...\n", template);
}

char* podman_build_join(podman_build_job_t* job) {
    if (job->threaded) {
        pthread_join(job->thread, NULL);
    }

    return job->sha;
}

bool podman_build_level(const dep_level_t* level) {
    /* + 1 so an empty level never asks for calloc(0) */
    podman_build_job_t* jobs = calloc(level->count + 1, sizeof(*jobs));
    if (jobs == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate build jobs!\n");
        exit(1);
    }

    for (size_t i = 0; i < level->count; i++) {
        podman_build_start(&jobs[i], level->nodes[i]->name);
    }

    bool built = true;
    for (size_t i = 0; i < level->count; i++) {
        char* sha = podman_build_join(&jobs[i]);
        if (sha == NULL) {
            built = false;
        }

        free(sha);
    }

    free(jobs);
    return built;
}
