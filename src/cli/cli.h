#ifndef CLI_CLI_H
#define CLI_CLI_H

int cli_ls(int fd);
int cli_templates(int fd);
int cli_create(int fd, const char* template, const char* name);
int cli_rm(int fd, const char* name);
int cli_attach(int fd);

#endif // CLI_CLI_H
