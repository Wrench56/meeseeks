#include "cforge.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define BUILD_DIR "build"

#if defined(__x86_64__)
#define CFI_FLAGS " -fcf-protection=full"
#elif defined(__aarch64__)
#define CFI_FLAGS " -mbranch-protection=standard"
#else
#define CFI_FLAGS ""
#endif

#define HARDEN_FLAGS                                                           \
    "-fstack-protector-strong -fstack-clash-protection -fPIE -pie "            \
    "-Wl,-z,relro,-z,now -Wl,-z,noexecstack" CFI_FLAGS

#define CFLAGS "-std=c11 -Wall -Wextra -pthread -Iincludes -Isrc " HARDEN_FLAGS

/* FORTIFY_SOURCE needs optimization */
#define RELEASE_FLAGS                                                          \
    "-O2 -DNDEBUG -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=3 -flto "                \
    "-ffunction-sections -fdata-sections -Wl,--gc-sections -s"

#define DEBUG_FLAGS "-O0 -g"

#define PKG_CONFIG                                                             \
    "PKG_CONFIG_PATH=\"/usr/local/lib/pkgconfig"                               \
    "${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}\" pkg-config"

#define LIBSSH "$(" PKG_CONFIG " --cflags --libs libssh)"

#define DAEMON_DEPS "libcurl yyjson"
#define DAEMON_LIBS                                                            \
    "$(" PKG_CONFIG " --cflags --libs " DAEMON_DEPS ") -larchive"

#ifdef __FreeBSD__
/* FreeBSD has libnv in base */
#define CLI_DEPS "libssh"
#define LIBNV "-lnv"
#else // !__FreeBSD__
#define CLI_DEPS "libnv libssh"
#define LIBNV "$(" PKG_CONFIG " --cflags --libs libnv)"
#endif

#define CC_TAG "[  " CF_YELLOW "CC" CF_RESET "  ] "

static bool is_debug(void) {
    const char* debug = getenv("DEBUG");
    return debug != NULL && strcmp(debug, "1") == 0;
}

static void build_bin(
    const char* name,
    const char* const* srcs,
    const char* out,
    const char* libs
) {
    char* files[256];
    size_t count = 0;
    bool debug = is_debug();
    printf(CC_TAG "Building %s (%s)...\n", name, debug ? "debug" : "release");
    for (const char* const* src = srcs; *src != NULL; src++) {
        cf_glob_t glob = CF_GLOB(*src);
        for (size_t i = 0; i < glob.c && count < 256; i++) {
            printf(CC_TAG "  %s\n", glob.p[i]);
            files[count++] = glob.p[i];
        }
    }

    CF_MKDIR(BUILD_DIR);
    CF_RUN(
        "cc " CFLAGS " %s -o %s %s " LIBNV " %s",
        debug ? DEBUG_FLAGS : RELEASE_FLAGS,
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

CF_TARGET(cli, CF_HELP_STRING("Build the CLI")) {
    CF_RUN(PKG_CONFIG " --exists --print-errors " CLI_DEPS);
    build_bin(
        "cli",
        (const char*[]) { "src/cli/*.c", NULL },
        BUILD_DIR "/meeseeks",
        LIBSSH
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
