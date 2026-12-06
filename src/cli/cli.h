#ifndef CLI_CLI_H
#define CLI_CLI_H

int cli_ls(int fd);
int cli_templates(int fd);
int cli_rm(int fd, const char* name);

#endif // CLI_CLI_H
