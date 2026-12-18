#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/nv.h>
#include <sys/stat.h>
#include <unistd.h>

#include <curl/curl.h>
#include <yyjson.h>

#include "common/protocol.h"
#include "daemon/podman/api.h"
#include "daemon/podman/ls.h"
#include "daemon/podman/run.h"

/* ocijail turns annotations with this prefix into jail parameters */
#define JAIL_PREFIX "org.freebsd.jail."

/* Templates ask for jail parameters with labels on their image */
static bool add_jail_annotations(
    podman_conn_t* conn,
    const char* template,
    yyjson_mut_doc* doc,
    yyjson_mut_val* host
) {
    char path[PATH_MAX];
    char* escaped = curl_easy_escape(conn->curl, template, 0);
    snprintf(path, sizeof(path), "images/localhost/%s/json", escaped);
    curl_free(escaped);

    yyjson_doc* image = podman_request(conn, path)
        ? yyjson_read(conn->resp.memory, conn->resp.size, 0)
        : NULL;
    if (image == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Could not inspect the image of template \"%s\"!\n",
            template
        );
        return false;
    }

    yyjson_mut_val* annotations = yyjson_mut_obj_add_obj(
        doc,
        host,
        "Annotations"
    );
    yyjson_val* labels = yyjson_doc_ptr_get(image, "/Config/Labels");
    yyjson_val *key, *val;
    size_t idx, max;
    yyjson_obj_foreach(labels, idx, max, key, val) {
        if (strncmp(yyjson_get_str(key), JAIL_PREFIX, strlen(JAIL_PREFIX)) ==
            0) {
            yyjson_mut_obj_add(
                annotations,
                yyjson_val_mut_copy(doc, key),
                yyjson_val_mut_copy(doc, val)
            );
        }
    }

    yyjson_doc_free(image);
    return true;
}

char* podman_run(const char* template, const char* name) {
    if (name[0] == '\0' || name[0] == '.' || strchr(name, '/') != NULL) {
        return NULL;
    }

    /*
     * Bind /var/run/meeseeks/ in the container to be at
     * /var/run/meeseeks/c/<containername>/
     * 
     * The reason for this is so dtach can share its UNIX
     * socket inside the container with the host, and eventually
     * the client connects to it through SSH.
     */
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), MEESEEKS_AGENT_DIR "/%s", name);
    if (mkdirat(agent_dirfd, name, 0700) < 0 && errno != EEXIST) {
        fprintf(stderr, "meeseeksd: %s: %s\n", dir, strerror(errno));
        return NULL;
    }

#if defined(__FreeBSD__)
    if (fchownat(agent_dirfd, name, podman_agent_uid, podman_agent_gid, 0) <
        0) {
        fprintf(stderr, "meeseeksd: %s: %s\n", dir, strerror(errno));
        return NULL;
    }
#elif defined(__linux__)
    /* 
     * Landlock does not have any chown capabilities...
     * seccomp does not check fchownat() path so it only allows fchown()...
     *
     * Typical shitty and incohesive ad-hoc Linux security
     */
    struct stat st;
    if (fstatat(agent_dirfd, name, &st, AT_SYMLINK_NOFOLLOW) < 0) {
        fprintf(stderr, "meeseeksd: %s: %s\n", dir, strerror(errno));
        return NULL;
    }

    /* Without CAP_DAC_OVERRIDE, the agent's own can't be opened anymore */
    if (st.st_uid != podman_agent_uid || st.st_gid != podman_agent_gid) {
        int dir_fd = openat(
            agent_dirfd,
            name,
            O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC
        );
        if (dir_fd < 0 ||
            fchown(dir_fd, podman_agent_uid, podman_agent_gid) < 0) {
            fprintf(stderr, "meeseeksd: %s: %s\n", dir, strerror(errno));
            if (dir_fd >= 0) {
                close(dir_fd);
            }
            return NULL;
        }
        close(dir_fd);
    }
#else
#error "Your platform is unsupported!"
#endif

    podman_conn_t conn;
    if (!conn_open(&conn)) {
        return NULL;
    }

    char image[PATH_MAX];
    char user[32];
    char bind[sizeof(dir) + sizeof(":/var/run/meeseeks")];
    snprintf(image, sizeof(image), "localhost/%s", template);
    snprintf(user, sizeof(user), "%u:%u", podman_agent_uid, podman_agent_gid);
    snprintf(bind, sizeof(bind), "%s:/var/run/meeseeks", dir);

    yyjson_mut_doc* doc = yyjson_mut_doc_new(NULL);
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_str(doc, root, "Image", image);
    yyjson_mut_obj_add_str(doc, root, "User", user);

    yyjson_mut_val* host = yyjson_mut_obj_add_obj(doc, root, "HostConfig");
    yyjson_mut_val* binds = yyjson_mut_obj_add_arr(doc, host, "Binds");
    yyjson_mut_arr_add_str(doc, binds, bind);
    if (!add_jail_annotations(&conn, template, doc, host)) {
        yyjson_mut_doc_free(doc);
        conn_close(&conn);
        return NULL;
    }

    /*
     * FIXME: Drop once Podman is patched!
     *
     * On FreeBSD, meeseeksd runs Podman inside a jail:
     * https://github.com/Wrench56/jails/tree/main/jails/meeseeks
     *
     * For bridge networking, Podman gives every container its own network
     * jail, created with devfs_ruleset=4 and enforce_statfs=0 hardcoded...
     * A nested jail can't have a different ruleset or a lower
     * enforce_statfs than its parent, so creating it fails.
     * With host networking, the container shares the meeseeks
     * jail's network, and no network jail is created at all.
     */
    yyjson_mut_obj_add_str(doc, host, "NetworkMode", "host");

    /* Marks the container as a Meeseeks specific one */
    yyjson_mut_val* labels = yyjson_mut_obj_add_obj(doc, root, "Labels");
    yyjson_mut_obj_add_str(doc, labels, PODMAN_TEMPLATE_LABEL, template);
    char* body = yyjson_mut_write(doc, 0, NULL);
    yyjson_mut_doc_free(doc);
    if (body == NULL) {
        conn_close(&conn);
        return NULL;
    }

    struct curl_slist* headers = curl_slist_append(
        NULL,
        "Content-Type: application/json"
    );
    curl_easy_setopt(conn.curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, body);

    char create[PATH_MAX];
    char* escaped = curl_easy_escape(conn.curl, name, 0);
    snprintf(create, sizeof(create), "containers/create?name=%s", escaped);
    curl_free(escaped);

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
    nvlist_t* list = podman_ls();
    podman_conn_t conn;
    if (list == NULL || !conn_open(&conn)) {
        nvlist_destroy(list);
        return false;
    }

    curl_easy_setopt(conn.curl, CURLOPT_POSTFIELDS, "");

    int type;
    void* cookie = NULL;
    const char* name;
    char path[PATH_MAX];
    bool started = true;
    while ((name = nvlist_next(list, &type, &cookie)) != NULL) {
        /* Already running answers 304 */
        snprintf(path, sizeof(path), "containers/%s/start", name);
        started &= podman_request(&conn, path);
    }

    conn_close(&conn);
    nvlist_destroy(list);
    return started;
}

bool podman_rm(const char* name) {
    nvlist_t* list = podman_ls();
    if (list == NULL || !nvlist_exists_string(list, name)) {
        fprintf(stderr, "meeseeksd: No container \"%s\" to remove!\n", name);
        nvlist_destroy(list);
        return false;
    }

    nvlist_destroy(list);

    podman_conn_t conn;
    if (!conn_open(&conn)) {
        return false;
    }

    char path[PATH_MAX];
    snprintf(path, sizeof(path), "containers/%s?force=true", name);
    curl_easy_setopt(conn.curl, CURLOPT_CUSTOMREQUEST, "DELETE");
    bool removed = podman_request(&conn, path);

    conn_close(&conn);

#if defined(__FreeBSD__)
    /*
     * FIXME: Drop once FreeBSD and ocijail patches land!
     *
     * ocijail (in a jail) can't unmount the files Podman mounts
     * into the container (https://reviews.freebsd.org/D59464),
     * thus deleting them fails with "Device busy" (only the
     * host can remove the leaked mounts).
     *
     * Podman forgets the container anyway.
     */

    if (!removed) {
        list = podman_ls();
        if (list != NULL) {
            removed = !nvlist_exists_string(list, name);
            nvlist_destroy(list);
        }
    }

#endif

    return removed;
}
