#ifndef DAEMON_DEPTREE_H
#define DAEMON_DEPTREE_H

#include <stddef.h>

#define PODMAN_TEMPLATES_DIR "templates/"

#if defined(__FreeBSD__)
#define PODMAN_CONTAINERFILE_OS_SPEC "Containerfile.freebsd"
#elif defined(__linux__)
#define PODMAN_CONTAINERFILE_OS_SPEC "Containerfile.linux"
#else
#error "Unknown daemon platform!"
#endif

#define GRAPH_ARRAY_INITIAL_ELEMSIZE 32

typedef struct dep_node {
    const char* name;
    const char* depends_on;
    struct dep_node* predecessor;
} dep_node_t;

typedef struct {
    dep_node_t** nodes;
    size_t count;
} dep_level_t;

dep_level_t* build_dep_tree(dep_level_t* levels);
void free_dep_tree(dep_level_t* levels);
const char* template_containerfile(const char* template_name);

#endif // DAEMON_DEPTREE_H
