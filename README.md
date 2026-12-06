# Meeseeks

## Installation

### Prerequisites

Make sure your SSH server is either OpenSSH or the connection goes through Tailscale. Only these two support native forwarding of Unix sockets which is necessary for meeseeks to function properly!

Additionally, the following packages are required to build the project:

```
libnv
pkgconf
libssh
libcurl
libarchive
yyjson
```

Technically, `libssh` is a client-only requirement, while `libcurl`, `libarchive`, and `yyjson` are daemon-only requirements.

#### libnv

FreeBSD provides [libnv](https://man.freebsd.org/cgi/man.cgi?query=libnv) by default. However, on Linux (or Windows for that matter), there aren't many alternatives. You may use [my port of libnv](https://github.com/Wrench56/libnv-port) which is up-to-date by design.

### Build

To build the client, run:

```sh
./repo-init.sh
./cforge.h cli
```

### Daemon

To build the daemon, run:

```sh
./repo-init.sh
./cforge.h daemon
```
