#ifndef CLI_SSH_H
#define CLI_SSH_H

#include <libssh/libssh.h>

ssh_session ssh_connect_daemon(const char* host, const char* user);
ssh_channel ssh_forward(ssh_session session, const char* usock_path);

#endif // CLI_SSH_H
