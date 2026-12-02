#ifndef COMMON_COMM_SSH
#define COMMON_COMM_SSH

#include <libssh/libssh.h>

ssh_session ssh_connect_daemon(const char* host, const char* user);
ssh_channel ssh_forward(ssh_session session, const char* usock_path);

#endif // COMMON_COMM_SSH
