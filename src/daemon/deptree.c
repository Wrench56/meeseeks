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

typedef enum {
    DEPTH_CYCLE = -1,
    DEPTH_MISSING = -2,
} dep_error_t;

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

static build_wave_t* build_tasklist(size_t* out_wave_count) {
    /* + 1 so an empty graph never asks for calloc(0) */
    build_wave_t* waves = calloc(graph_count + 1, sizeof(build_wave_t));
    if (waves == NULL) {
        fprintf(stderr, "meeseeksd: Could not allocate build waves!\n");
        exit(1);
    }

    size_t max_wave = 0;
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
            waves[depth].nodes,
            (waves[depth].count + 1) * sizeof(dep_node_t*)
        );
        if (nodes == NULL) {
            fprintf(stderr, "meeseeksd: Could not grow build wave!\n");
            exit(1);
        }

        waves[depth].nodes = nodes;
        waves[depth].nodes[waves[depth].count++] = &graph[i];
        if ((size_t) depth + 1 > max_wave) {
            max_wave = (size_t) depth + 1;
        }
    }

    *out_wave_count = max_wave;
    return waves;
}

#if !defined(NDEBUG)
__attribute__((unused)) static void graph_print(void) {
    if (graph_count == 0) {
        return;
    }

    build_wave_t* waves = calloc(graph_count, sizeof(build_wave_t));
    if (waves == NULL) {
        fprintf(stderr, "meeseeksd: Out of memory in graph_print!\n");
        return;
    }

    size_t wave_count = 0;
    for (size_t i = 0; i < graph_count; i++) {
        int32_t depth = get_depth(&graph[i], 0);
        if (depth < 0) {
            continue;
        }

        dep_node_t** tmp = realloc(
            waves[depth].nodes,
            (waves[depth].count + 1) * sizeof(dep_node_t*)
        );
        if (tmp == NULL) {
            fprintf(stderr, "meeseeksd: Out of memory in graph_print!\n");
            goto cleanup;
        }

        waves[depth].nodes = tmp;
        waves[depth].nodes[waves[depth].count++] = &graph[i];
        if ((size_t) depth + 1 > wave_count) {
            wave_count = (size_t) depth + 1;
        }
    }

    puts("");
    for (size_t w = 0; w < wave_count; w++) {
        for (size_t i = 0; i < waves[w].count; i++) {
            /* Indent each dependency layer */
            for (size_t tmp = 0; tmp < w; tmp++) {
                printf("    ");
            }

            const dep_node_t* node = waves[w].nodes[i];
            printf("%s\n", node->name);
        }
    }
    fflush(stdout);

cleanup:
    for (size_t w = 0; w < graph_count; w++) {
        free(waves[w].nodes);
    }
    free(waves);
}
#else
__attribute__((unused)) static void graph_print(void) {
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

static void scan_containerfile(char* template_name, char* containerfile) {
    FILE* fp = fopen(containerfile, "r");
    if (fp == NULL) {
        return;
    }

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
                        "meeseeksd: Could not allocate memory for graph string!"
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
                        "meeseeksd: Could not allocate memory for graph string!"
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
    fclose(fp);
}

static void resolve_template_dep(char* template_name) {
    char podman_container_name
        [sizeof(PODMAN_TEMPLATES_DIR) + NAME_MAX +
         sizeof(PODMAN_CONTAINERFILE_OS_SPEC)];
    snprintf(
        podman_container_name,
        sizeof(podman_container_name),
        PODMAN_TEMPLATES_DIR "%s/%s",
        template_name,
        PODMAN_CONTAINERFILE_OS_SPEC
    );

    /* OS specific file exists and takes precedence over general Containerfile */
    if (access(podman_container_name, F_OK) == 0) {
        scan_containerfile(template_name, podman_container_name);
        return;
    }

    snprintf(
        podman_container_name,
        sizeof(podman_container_name),
        PODMAN_TEMPLATES_DIR "%s/%s",
        template_name,
        "Containerfile"
    );

    /* Use general Containerfile */
    if (access(podman_container_name, F_OK) == 0) {
        scan_containerfile(template_name, podman_container_name);
        return;
    }

    fprintf(
        stderr,
        "meeseeksd: Template directory \"%s\" does not contain any "
        "Containerfile!\n",
        template_name
    );
}

build_wave_t* build_dep_tree(void) {
    graph_clear();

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

    size_t wave_count = 0;
    return build_tasklist(&wave_count);
}
