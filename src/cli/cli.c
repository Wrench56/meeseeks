#include <stdio.h>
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
        printf("%s\t%s\n", name, nvlist_get_string(containers, name));
    }

    nvlist_destroy(res);
    return 0;
}
