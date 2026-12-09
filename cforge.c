#include "cforge.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#define BUILD_DIR "build"
#define CFLAGS "-std=c11 -Wall -Wextra -O2 -g -pthread -Iincludes -Isrc"

#define COMMON_LIB BUILD_DIR "/libcommon.a"

#define PKG_CONFIG                                                             \
    "PKG_CONFIG_PATH=\"/usr/local/lib/pkgconfig"                               \
    "${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}\" pkg-config"

#define LIBSSH "$(" PKG_CONFIG " --cflags --libs libssh)"

#define DAEMON_DEPS "libcurl yyjson"
#define DAEMON_LIBS                                                            \
    "$(" PKG_CONFIG " --cflags --libs " DAEMON_DEPS ") -larchive"

#ifdef __FreeBSD__
/* FreeBSD has libnv in base */
#define COMMON_DEPS "libssh"
#define LIBNV "-lnv"
#else // !__FreeBSD__
#define COMMON_DEPS "libnv libssh"
#define LIBNV "$(" PKG_CONFIG " --cflags --libs libnv)"
#endif

#define CC_TAG "[  " CF_YELLOW "CC" CF_RESET "  ] "

static cf_glob_t glob_srcs(const char* name, const char* srcs) {
    cf_glob_t files = CF_GLOB(srcs);

    printf(CC_TAG "Building %s...\n", name);
    for (size_t i = 0; i < files.c; i++) {
        printf(CC_TAG "  %s\n", files.p[i]);
    }

    return files;
}

static void build_bin(
    const char* name,
    const char* const* srcs,
    const char* out,
    const char* libs
) {
    char* files[256];
    size_t count = 0;
    printf(CC_TAG "Building %s...\n", name);
    for (const char* const* src = srcs; *src != NULL; src++) {
        cf_glob_t glob = CF_GLOB(*src);
        for (size_t i = 0; i < glob.c && count < 256; i++) {
            printf(CC_TAG "  %s\n", glob.p[i]);
            files[count++] = glob.p[i];
        }
    }

    CF_MKDIR(BUILD_DIR);
    CF_RUN(
        "cc " CFLAGS " -o %s %s " LIBNV " %s",
        out,
        CF_JOIN(files, " ", count),
        libs
    );
}

static const char* as_root(void) {
    const char* sudo = getenv("SUDO");
    if (getuid() == 0) {
        return "";
    } else if (sudo != NULL && sudo[0] != '\0') {
        return sudo;
    } else if (system("command -v sudo > /dev/null") == 0) {
        return "sudo";
    } else if (system("command -v doas > /dev/null") == 0) {
        return "doas";
    }

    return NULL;
}

CF_TARGET(common, CF_HIDDEN) {
    cf_glob_t files = glob_srcs("common", "src/common/*/*.c");
    char** objs = CF_MAPA(
        files.p,
        files.c,
        CF_MAP_PARENT(BUILD_DIR),
        CF_MAP_EXT("o")
    );

    // clang-format off
    for CF_GLOBS_EACH("src/common/*/", dir) {
        CF_MKDIR(CF_MAP(dir, CF_MAP_PARENT(BUILD_DIR)));
    }
    // clang-format on

    CF_RUN(PKG_CONFIG " --exists --print-errors " COMMON_DEPS);
    for (size_t i = 0; i < files.c; i++) {
        CF_RUN(
            "cc " CFLAGS " $(" PKG_CONFIG " --cflags " COMMON_DEPS ") "
            "-c -o %s %s",
            objs[i],
            files.p[i]
        );
    }

    CF_RUN(
        "rm -f " COMMON_LIB " && ar rcs " COMMON_LIB " %s",
        CF_JOIN(objs, " ", files.c)
    );
}

CF_TARGET(cli, CF_DEPENDS(common), CF_HELP_STRING("Build the CLI")) {
    build_bin(
        "cli",
        (const char*[]) { "src/cli/*.c", NULL },
        BUILD_DIR "/meeseeks",
        COMMON_LIB " " LIBSSH
    );
}

CF_TARGET(daemon, CF_HELP_STRING("Build the daemon")) {
    build_bin(
        "daemon",
        (const char*[]) { "src/daemon/*.c", "src/daemon/podman/*.c", NULL },
        BUILD_DIR "/meeseeksd",
        DAEMON_LIBS
    );
}

CF_TARGET(install, CF_DEPENDS(cli), CF_HELP_STRING("Install the CLI")) {
    const char* cmd = "install -m 755 " BUILD_DIR
                      "/meeseeks /usr/local/bin/me6";
    const char* sudo = as_root();
    if (sudo != NULL) {
        CF_RUN("%s %s", sudo, cmd);
    } else {
        CF_RUN("su root -c '%s'", cmd);
    }
}

CF_TARGET(
    build,
    CF_DEPENDS(cli),
    CF_DEPENDS(daemon),
    CF_HELP_STRING("Build everything")
) {
    CF_NOP();
}
