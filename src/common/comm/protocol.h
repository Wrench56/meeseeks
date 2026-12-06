#ifndef COMMON_COMM_PROTOCOL
#define COMMON_COMM_PROTOCOL

#define MEESEEKS_SOCK_PATH "/var/run/meeseeks/me6.sock"

/*
 * Unfortunately, Tailscale SSH only forwards Unix sockets under:
 *  - /tmp
 *  - /home/user
 *  - /run/user/uid
 *  and does not forward from something standard such as /var/run/
 *  which is the perfectly valid Unix way of doing things... clearly
 *  we devolved to do things the incoherent Linux way...
 *
 *  Anyways, Tailscale was stupid enough (I love you guys, but really?!)
 *  however to not check for symlinks...
 *  As such, I am able to symlink the MEESEEKS_SOCK_PATH to /tmp/me6.sock
 *  without any resistance... This is cross-platform compatible as such
 *  and only slightly bothers my eyes.
 */
#define MEESEEKS_SOCK_LINK "/tmp/me6.sock"
#define MEESEEKS_GROUP "meeseeks"

/* The directory containing the dtach UNIX socket per container */
#define MEESEEKS_AGENT_DIR "/var/run/meeseeks/c"
#define MEESEEKS_AGENT_LINK "/tmp/me6.d"

typedef enum {
    MSG_INVALID = 0,
    MSG_ACQUIRE_LEASE = 1,
    MSG_RELEASE_LEASE = 2,
    MSG_LS_TEMPLATES = 3,
    MSG_LS = 4,
    MSG_CREATE = 5,
    MSG_ATTACH = 6,
    MSG_RM = 7,
} msg_type_t;

#endif // COMMON_COMM_PROTOCOL
