#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <sys/nv.h>

#include <yyjson.h>

#include "daemon/podman/api.h"
#include "daemon/podman/ls.h"
#include "daemon/podman/run.h"

nvlist_t* podman_ls(void) {
    podman_conn_t conn;
    if (!conn_open(&conn) ||
        !podman_request(&conn, "containers/json?all=true")) {
        fprintf(stderr, "meeseeksd: Could not list containers!\n");
        return NULL;
    }

    yyjson_doc* doc = yyjson_read(conn.resp.memory, conn.resp.size, 0);
    nvlist_t* list = nvlist_create(0);

    size_t i;
    size_t count;
    yyjson_val* container;
    yyjson_arr_foreach(yyjson_doc_get_root(doc), i, count, container) {
        const char* template = yyjson_get_str(
            yyjson_ptr_get(container, "/Labels/" PODMAN_TEMPLATE_LABEL)
        );
        const char* name = yyjson_get_str(
            yyjson_ptr_get(container, "/Names/0")
        );
        if (template == NULL || name == NULL) {
            continue;
        }

        if (name[0] == '/') {
            name++;
        }

        nvlist_add_string(list, name, template);
    }

    yyjson_doc_free(doc);
    conn_close(&conn);
    return list;
}
