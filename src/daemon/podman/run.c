#define _POSIX_C_SOURCE 200809L

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "daemon/podman/api.h"
#include "daemon/podman/run.h"

char* podman_run(const char* template, const char* name) {
    char image[PATH_MAX];
    snprintf(image, sizeof(image), "localhost/%s", template);

    yyjson_mut_doc* doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "Image", image);

    /* Marks the container as a Meeseeks specific one */
    yyjson_mut_val* labels = yyjson_mut_obj_add_obj(doc, root, "Labels");
    yyjson_mut_obj_add_str(doc, labels, PODMAN_TEMPLATE_LABEL, template);
    char* body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);

    podman_conn_t conn;
    if (body == NULL || !conn_open(&conn)) {
        free(body);
        return NULL;
    }

    struct curl_slist* headers = curl_slist_append(
        NULL,
        "Content-Type: application/json"
    );
    curl_easy_setopt(conn.curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, body);

    /* Podman picks a random name if one was not supplied... */
    char create[PATH_MAX];
    if (name != NULL) {
        snprintf(create, sizeof(create), "containers/create?name=%s", name);
    } else {
        snprintf(create, sizeof(create), "containers/create");
    }

    char* id = NULL;
    if (podman_request(&conn, create)) {
        yyjson_doc* created = yyjson_read(conn.resp.memory, conn.resp.size, 0);
        const char* created_id = yyjson_get_str(
            yyjson_obj_get(yyjson_doc_get_root(created), "Id")
        );
        if (created_id != NULL) {
            id = strdup(created_id);
        }
        yyjson_doc_free(created);
    }

    if (id != NULL) {
        char path[128];
        snprintf(path, sizeof(path), "containers/%s/start", id);
        curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, "");
        if (!podman_request(&conn, path)) {
            free(id);
            id = NULL;
        }
    }

    if (id == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Could not run template \"%s\"!\n",
            template
        );
    }

    conn_close(&conn);
    curl_slist_free_all(headers);
    free(body);
    return id;
}

bool podman_start_all(void) {
    podman_conn_t conn;
    if (!conn_open(&conn) ||
        !podman_request(&conn, "containers/json?all=true")) {
        fprintf(stderr, "meeseeksd: Could not list containers!\n");
        return false;
    }

    yyjson_doc* doc = yyjson_read(conn.resp.memory, conn.resp.size, 0);
    curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, "");

    size_t i;
    size_t count;
    char path[128];
    yyjson_val* container;
    bool started = true;
    yyjson_arr_foreach(yyjson_doc_get_root(doc), i, count, container) {
        const char* id = yyjson_get_str(yyjson_obj_get(container, "Id"));
        if (!yyjson_ptr_get(container, "/Labels/" PODMAN_TEMPLATE_LABEL) ||
            id == NULL) {
            continue;
        }

        /* Already running answers 304 */
        snprintf(path, sizeof(path), "containers/%s/start", id);
        started &= podman_request(&conn, path);
    }

    yyjson_doc_free(doc);
    conn_close(&conn);
    return started;
}
