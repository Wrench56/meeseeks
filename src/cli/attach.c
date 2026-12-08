#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "cli/cli.h"

int cli_attach(int fd) {
    /* 
     * My fork (Wrench56/dtach) supports attaching to an already
     * connected socket by doing `fd:<N>`.
     *
     * You can also get this working with vanilla dtach using a
     * temporary relay socket, but for now, I am too lazy to do it.
     * Besides, on the client, it is beneficial to run my fork anyways,
     * as Kitty features are supported better by it. Also, redrawing Pi
     * correctly depends on the newly added resize redraw method...
     */
    char sock[16];
    snprintf(sock, sizeof(sock), "fd:%d", fd);

    /* Start from an empty terminal, scrollback included */
    fputs("\033[H\033[2J\033[3J", stdout);
    fflush(stdout);

    /* dtach takes over the terminal */
    pid_t pid = fork();
    if (pid == 0) {
        execlp(
            "dtach",
            "dtach",
            "-a",
            sock,
            "-e",
            "^C",
            "-r",
            "resize",
            (char*) NULL
        );
        fprintf(stderr, "Can't run dtach: %s\n", strerror(errno));
        exit(127);
    }

    int status = 1;
    if (pid < 0 || waitpid(pid, &status, 0) < 0) {
        return 1;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return 1;
    }

    return 0;
}
