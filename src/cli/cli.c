#include <stdio.h>
#include <string.h>
#include <sys/nv.h>

#include "cli/cli.h"
#include "common/comm/protocol.h"

int cli_ls(int fd) {
    nvlist_t* req = nvlist_create(0);
    nvlist_add_number(req, "cmd", MSG_LS);

    nvlist_t* res = nvlist_xfer(fd, req, 0);
    if (res == NULL) {
        fprintf(stderr, "No response from the daemon!\n");
        return 1;
    }

    if (nvlist_get_number(res, "error") != 0 ||
        !nvlist_exists_nvlist(res, "containers")) {
        fprintf(stderr, "The daemon could not list containers!\n");
        nvlist_destroy(res);
        return 1;
    }

    const nvlist_t* containers = nvlist_get_nvlist(res, "containers");
    int type;
    void* cookie = NULL;
    const char* name;
    while ((name = nvlist_next(containers, &type, &cookie)) != NULL) {
        printf("%s [%s]\n", name, nvlist_get_string(containers, name));
    }

    nvlist_destroy(res);
    return 0;
}

int cli_templates(int fd) {
    nvlist_t* req = nvlist_create(0);
    nvlist_add_number(req, "cmd", MSG_LS_TEMPLATES);

    nvlist_t* res = nvlist_xfer(fd, req, 0);
    if (res == NULL) {
        fprintf(stderr, "No response from the daemon!\n");
        return 1;
    }

    if (nvlist_get_number(res, "error") != 0 ||
        !nvlist_exists_nvlist(res, "templates")) {
        fprintf(stderr, "The daemon could not list templates!\n");
        nvlist_destroy(res);
        return 1;
    }

    const nvlist_t* templates = nvlist_get_nvlist(res, "templates");
    int type;
    void* cookie = NULL;
    const char* name;
    while ((name = nvlist_next(templates, &type, &cookie)) != NULL) {
        printf("%s [%s]\n", name, nvlist_get_string(templates, name));
    }

    nvlist_destroy(res);
    return 0;
}

int cli_create(int fd, const char* template, const char* name) {
    nvlist_t* req = nvlist_create(0);
    nvlist_add_number(req, "cmd", MSG_CREATE);
    nvlist_add_string(req, "template", template);
    nvlist_add_string(req, "name", name);

    nvlist_t* res = nvlist_xfer(fd, req, 0);
    if (res == NULL) {
        fprintf(stderr, "No response from the daemon!\n");
        return 1;
    }

    int err = (int) nvlist_get_number(res, "error");
    nvlist_destroy(res);
    if (err != 0) {
        fprintf(stderr, "Could not create \"%s\": %s\n", name, strerror(err));
        return 1;
    }

    return 0;
}

int cli_rm(int fd, const char* name) {
    nvlist_t* req = nvlist_create(0);
    nvlist_add_number(req, "cmd", MSG_RM);
    nvlist_add_string(req, "name", name);

    nvlist_t* res = nvlist_xfer(fd, req, 0);
    if (res == NULL) {
        fprintf(stderr, "No response from the daemon!\n");
        return 1;
    }

    int err = (int) nvlist_get_number(res, "error");
    nvlist_destroy(res);
    if (err != 0) {
        fprintf(stderr, "Could not remove \"%s\": %s\n", name, strerror(err));
        return 1;
    }

    return 0;
}
