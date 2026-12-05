#if defined(__linux__)
/* scandirat() is an extension */
#define _GNU_SOURCE
#endif

#include <dirent.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "daemon/deptree.h"

enum {
    DEPTH_CYCLE = -1,
    DEPTH_MISSING = -2,
};

/* "templates/<name>/Containerfile.<os>" */
#define TEMPLATE_PATH_MAX                                                      \
    (sizeof(PODMAN_TEMPLATES_DIR) + NAME_MAX +                                 \
     sizeof(PODMAN_CONTAINERFILE_OS_SPEC))

static dep_node_t* graph = NULL;
static size_t graph_size = 0;
static size_t graph_count = 0;

static dep_node_t* graph_push(void) {
    if (graph_count == graph_size) {
        const size_t new_size = graph_size == 0 ? GRAPH_ARRAY_INITIAL_ELEMSIZE
                                                : graph_size * 2;
        dep_node_t* tmp = realloc(graph, new_size * sizeof(dep_node_t));
        if (tmp == NULL) {
            fprintf(stderr, "meeseeksd: Could not grow graph array!\n");
            exit(1);
        }

        graph = tmp;
        graph_size = new_size;
    }

    return &graph[graph_count++];
}

static void graph_clear(void) {
    for (size_t i = 0; i < graph_count; i++) {
        free((char*) graph[i].name);
        free((char*) graph[i].depends_on);
    }

    graph_count = 0;
}

static int32_t get_depth(const dep_node_t* node, size_t steps) {
    if (steps > graph_count) {
        return DEPTH_CYCLE;
    }

    if (node->predecessor == NULL) {
        /* A local base image that no template provides */
        return node->depends_on == NULL ? 0 : DEPTH_MISSING;
    }

    int32_t depth = get_depth(node->predecessor, steps + 1);
    if (depth < 0) {
        return depth;
    }

    return depth + 1;
}

static dep_level_t* build_levels(size_t* out_level_count) {
    /* + 1 so an empty graph never asks for calloc(0) */
    dep_level_t* levels = calloc(graph_count + 1, sizeof(dep_level_t));
    if (levels == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate dependency levels!\n");
        exit(1);
    }

    size_t max_level = 0;
    for (size_t i = 0; i < graph_count; i++) {
        /* A broken template is skipped */
        int32_t depth = get_depth(&graph[i], 0);
        if (depth < 0) {
            fprintf(
                stderr,
                "meeseeksd: Skipping template \"%s\": base \"%s\" is %s!\n",
                graph[i].name,
                graph[i].depends_on,
                depth == DEPTH_CYCLE ? "in a cycle" : "unavailable"
            );
            continue;
        }

        dep_node_t** nodes = realloc(
            levels[depth].nodes,
            (levels[depth].count + 1) * sizeof(dep_node_t*)
        );
        if (nodes == NULL) {
            fprintf(stderr, "meeseeksd: Could not grow dependency level!\n");
            exit(1);
        }

        levels[depth].nodes = nodes;
        levels[depth].nodes[levels[depth].count++] = &graph[i];
        if ((size_t) depth + 1 > max_level) {
            max_level = (size_t) depth + 1;
        }
    }

    *out_level_count = max_level;
    return levels;
}

#if !defined(NDEBUG)
__attribute__((unused)) static void graph_print(const dep_level_t* levels) {
    if (graph_count == 0) {
        return;
    }

    puts("");
    for (size_t lvl = 0; levels[lvl].count != 0; lvl++) {
        for (size_t i = 0; i < levels[lvl].count; i++) {
            printf("%*s%s\n", (int) lvl * 4, "", levels[lvl].nodes[i]->name);
        }
    }
    fflush(stdout);
}
#else
__attribute__((unused)) static void graph_print(const dep_level_t* levels) {
    (void) levels;
    fprintf(
        stderr,
        "meeseeksd: Unsupported function \"graph_print\" called in release "
        "mode!\n"
    );
}
#endif

static void link_nodes(void) {
    for (size_t i = 0; i < graph_count; i++) {
        if (graph[i].depends_on == NULL) {
            continue;
        }

        for (size_t j = 0; j < graph_count; j++) {
            if (strcmp(graph[i].depends_on, graph[j].name) == 0) {
                graph[i].predecessor = &graph[j];
                break;
            }
        }
    }
}

static void scan_containerfile(char* template_name, FILE* fp) {
    char* line = NULL;
    size_t len = 0;
    while (getline(&line, &len, fp) != -1) {
        if (strncmp(line, "FROM", 4) == 0) {
            if (strncmp(line + 5, "\\", 1) == 0) {
                fprintf(
                    stderr,
                    "meeseeksd: Currently I don't support multiline FROM "
                    "keyword usage!\n"
                );
            } else if (strncmp(line + 5, "localhost/", 10) == 0) {
                char* image_name = line + 15;
                image_name[strcspn(image_name, ": \t\r\n")] = '\0';

                char* template_name_heap = strdup(template_name);
                char* depends_on_heap = strdup(image_name);
                if (template_name_heap == NULL || depends_on_heap == NULL) {
                    fprintf(
                        stderr,
                        "meeseeksd: Could not allocate memory for graph "
                        "string!\n"
                    );
                    exit(1);
                }

                *graph_push() = (dep_node_t) {
                    .name = template_name_heap,
                    .depends_on = depends_on_heap,
                    .predecessor = NULL,
                };
            } else {
                char* template_name_heap = strdup(template_name);
                if (template_name_heap == NULL) {
                    fprintf(
                        stderr,
                        "meeseeksd: Could not allocate memory for graph "
                        "string!\n"
                    );
                    exit(1);
                }

                *graph_push() = (dep_node_t) {
                    .name = template_name_heap,
                    .depends_on =
                        NULL, /* This node does not depend on any local images */
                    .predecessor = NULL
                };
            }

            goto cleanup;
        }
    }

    /* Error path */
    fprintf(
        stderr,
        "meeseeksd: Containerfile \"%s\" is missing FROM keyword!\n",
        template_name
    );

cleanup:
    free(line);
}

const char* template_containerfile(const char* template_name) {
    /* The OS specific file takes precedence over the general Containerfile */
    static const char* const containerfiles[] = {
        PODMAN_CONTAINERFILE_OS_SPEC,
        "Containerfile",
        NULL,
    };

    char path[TEMPLATE_PATH_MAX];
    struct stat st;
    for (const char* const* file = containerfiles; *file != NULL; file++) {
        snprintf(
            path,
            sizeof(path),
            PODMAN_TEMPLATES_DIR "%s/%s",
            template_name,
            *file
        );

        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
            return *file;
        }
    }

    return NULL;
}

static void resolve_template_dep(char* template_name) {
    const char* containerfile = template_containerfile(template_name);
    if (containerfile == NULL) {
        fprintf(
            stderr,
            "meeseeksd: Template directory \"%s\" does not contain any "
            "Containerfile!\n",
            template_name
        );
        return;
    }

    char path[TEMPLATE_PATH_MAX];
    snprintf(
        path,
        sizeof(path),
        PODMAN_TEMPLATES_DIR "%s/%s",
        template_name,
        containerfile
    );

    FILE* fp = fopen(path, "r");
    if (fp == NULL) {
        fprintf(stderr, "meeseeksd: Could not open \"%s\"!\n", path);
        return;
    }

    scan_containerfile(template_name, fp);
    fclose(fp);
}

dep_level_t* build_dep_tree(dep_level_t* levels) {
    free_dep_tree(levels);

    int templates_fd = open(PODMAN_TEMPLATES_DIR, O_RDONLY | O_DIRECTORY);
    struct dirent** entries = NULL;
    int n = scandirat(templates_fd, ".", &entries, NULL, alphasort);
    if (n < 0) {
        fprintf(stderr, "meeseeksd: Could not read templates directory!\n");
        exit(1);
    }

    struct stat st;
    for (int i = 0; i < n; i++) {
        char* name = entries[i]->d_name;
        if (name[0] != '.' && fstatat(templates_fd, name, &st, 0) == 0 &&
            S_ISDIR(st.st_mode)) {
            resolve_template_dep(name);
        }

        free(entries[i]);
    }

    free(entries);
    close(templates_fd);
    link_nodes();

    size_t level_count = 0;
    return build_levels(&level_count);
}

void free_dep_tree(dep_level_t* levels) {
    graph_clear();
    if (levels == NULL) {
        return;
    }

    for (size_t lvl = 0; levels[lvl].count != 0; lvl++) {
        free(levels[lvl].nodes);
    }

    free(levels);
}
