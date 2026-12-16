# Meeseeks

## Usage

First, you need to create a container from the available templates. List all templates with:

```sh
$ me6 templates
base []
```

As you can see, we have a single template called `base` that depends on no other templates (marked by the empty list `[]`).

Let's create a new named container:

```sh
$ me6 create base <name>
```

In my case, I used `test` as a name:

```sh
$ me6 ls
test [base]
```

Meeseeks lists the newly created container `test` along with its underlying template (`[base]`).

Next, attach to it using:

```sh
$ me6 attach <name>
```

Once you've run this, you should see your Pi agent! Press `Ctrl+C` to detach. The agent keeps running in the background under [dtach](https://github.com/Wrench56/dtach) on the remote machine.

Finally, to delete the container, run:

```sh
$ me6 rm <name>
```

## Installation

### Prerequisites

Make sure your SSH server is either OpenSSH or the connection goes through Tailscale. Only these two support native forwarding of UNIX sockets which is necessary for meeseeks to function properly!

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

## Setup

### Daemon

First, you need to enable Podman API through UNIX sockets.

#### systemd

```sh
systemctl enable --now podman.socket
```

#### OpenRC

```sh
rc-update add podman default
rc-service podman start
```

#### rc.d (FreeBSD)

```sh
sysrc podman_service_enable=YES
service podman_service start
```

The next step is to create the required users and groups for `meeseeksd`.

The `meeseeks` group may use the daemon socket. Every container runs as `meeseeksagent`, and clients log in as `meeseeksagent` to reach the daemon and attach to the agents' [dtach](https://github.com/Wrench56/dtach) sockets.

#### Linux

```sh
groupadd meeseeks
useradd -r -m -d /var/lib/meeseeksagent -s /usr/sbin/nologin -G meeseeks meeseeksagent
```

#### FreeBSD

```sh
pw groupadd meeseeks
pw useradd meeseeksagent -m -d /var/db/meeseeksagent -s /usr/sbin/nologin -G meeseeks
```

Next, you need to add your public key to the SSH server on the daemon's host.

> [!WARNING]
> Everyone whose public key is in `meeseeksagent`'s `authorized_keys` can use Meeseeks, including attaching to every agent!

#### Linux

```sh
install -d -m 700 -o meeseeksagent /var/lib/meeseeksagent/.ssh
cat yourkey.pub >> /var/lib/meeseeksagent/.ssh/authorized_keys
```

#### FreeBSD

```sh
install -d -m 700 -o meeseeksagent /var/db/meeseeksagent/.ssh
cat yourkey.pub >> /var/db/meeseeksagent/.ssh/authorized_keys
```

Next, you need to install the daemon. The daemon reads `templates/` from its working directory, which the services set to `/usr/local/share/meeseeks`.

```sh
install -m 755 build/meeseeksd /usr/local/bin/
install -d /usr/local/share/meeseeks
cp -R templates /usr/local/share/meeseeks/
```

Finally, you need to enable the `meeseeksd` service itself:

#### systemd

```sh
install -m 644 src/daemon/services/meeseeksd.service /etc/systemd/system/
systemctl daemon-reload
systemctl enable --now meeseeksd
```

#### OpenRC

```sh
install -m 755 src/daemon/services/meeseeksd.openrc /etc/init.d/meeseeksd
rc-update add meeseeksd default
rc-service meeseeksd start
```

#### rc.d (FreeBSD)

```sh
install -m 755 src/daemon/services/meeseeksd.rc /usr/local/etc/rc.d/meeseeksd
sysrc meeseeksd_enable=YES
service meeseeksd start
```

### Client

When you invoke `meeseeks attach`, it runs `dtach -a` locally, so install [my dtach](https://github.com/Wrench56/dtach) on the client too:

```sh
curl -fsSL https://github.com/Wrench56/dtach/archive/master.tar.gz | tar -xz
cd dtach-master
./configure
make
sudo install -m 755 dtach /usr/local/bin/
```

Next, set the host machine of the daemon:

```sh
export MEESEEKS_HOST=daemon-host
```

The client logs in as `meeseeksagent`, so set it as the user for that host in `~/.ssh/config`:

```text
Host daemon-host
    User meeseeksagent
```

Alternatively, `export MEESEEKS_USER=meeseeksagent` does the same.

The client can ask for a passphrase, however, it will do so on each run. If your key has a passphrase, it is advised to load it into an agent first to type it only once:

```sh
eval "$(ssh-agent -s)" && ssh-add
```

If you are using meeseeks without the flag `MEESEEKS_DISABLE_LOCK_MEMORY`, make sure you set the locked memory limit of the user running the CLI to around 32MiB, otherwise it refuses to log in.

#### Linux

```sh
mkdir -p /etc/security/limits.d
echo '<your user that uses the CLI> - memlock 32768' > /etc/security/limits.d/meeseeks.conf
```

#### FreeBSD

```sh
cat >> /etc/login.conf <<'EOF'
meeseeks:\
    :memorylocked=32M:\
    :tc=default:
EOF
cap_mkdb /etc/login.conf
pw usermod <your user that uses the CLI> -L meeseeks
```

Both apply from your next login.

To build the client without locking, add `-DMEESEEKS_DISABLE_LOCK_MEMORY` to `CFLAGS` in `cforge.c`.

## Security

- The client only talks to `meeseeksd` over SSH, by forwarding its UNIX socket, so the connection is as safe as your SSH setup. Since only [OpenSSH](https://man.openbsd.org/ssh#A) and [Tailscale](https://github.com/tailscale/tailscale/pull/19006) support UNIX socket forwarding (as such `meeseeks` is limited to these two servers), you are already forced to have an okay default setup (unless you deliberately made it weak...).
- The client only connects to a daemon host whose key is already in your `known_hosts`, and refuses one whose key is unknown or has changed. To accept a new host, connect to it once with `ssh` and check its fingerprint.
- Consistent use of UNIX users and groups. Only `root` and the `meeseeks` group can open the daemon's socket, and containers run as the unprivileged `meeseeksagent` user.
- On FreeBSD, Podman runs every container in its own jail through [ocijail](https://github.com/dfr/ocijail). On Linux, containers are isolated with [namespaces](https://man7.org/linux/man-pages/man7/namespaces.7.html), and [cgroups](https://man7.org/linux/man-pages/man7/cgroups.7.html) limit their resources.
- On FreeBSD, once `meeseeksd` has started, it enters [Capsicum](https://man.freebsd.org/cgi/man.cgi?capsicum)'s capability mode, so even if it is taken over, it can only make directories for containers, accept clients and talk to Podman. On Linux, similar protections exist through [Landlock](https://docs.kernel.org/userspace-api/landlock.html) and dropping capabilities, which limit `meeseeksd` to creating directories for containers and talking to Podman.
- While the client logs in, the passphrase of your SSH key and the decrypted key are handled carefully: with the locked memory limit [above](#client), neither can be swapped out (which would be an issue if you do not encrypt your swap. [Seriously, please encrypt your swap...](https://news.ycombinator.com/item?id=16009177)), and in release builds, no debugger can attach. Additionally, a crash dumps no core. The registers that could hold the passphrase are cleared by the compiler once the authentication has been done.
- Both `meeseeks` and `meeseeksd` are compiled with the usual security flags: source fortified all fortifiable calls, RPATH-less, PIE, hardware control-flow protection, RELRO, W^X, stack canaries & stack clash probes included.

### Gaps

- Containers use host networking for now (due to a Podman bug on FreeBSD that is hopefully going to be fixed soon!), so agents can reach services listening on the host's `localhost`.
- Templates are fully trusted, they can loosen their containers' jails with `org.freebsd.jail.*` labels. This is needed for e.g. [`freebsd-dev`](https://github.com/Wrench56/meeseeks/tree/main/templates/freebsd-dev), since only a root user may create a VM in [bhyve](https://bhyve.org/) (FreeBSD 16.0 adds a new option which allows a specific user to create VMs, I will mitigate this the moment that happens!).
