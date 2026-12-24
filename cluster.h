//              ---- cluster.h ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef cluster_h
#define cluster_h

#include "sys/types.h"
#include "net/cluster.h"

// What the machines send each other, to everyone on their networks. (The numbers have the
// smallest byte first)
//
// Each machine has a session with each other one, which both of them have a number for. What two
// machines do for each other is only for as long as that lasts: if either of them gives up on the
// other, it forgets its number. Then the other one finds out when they next hear from each other,
// even if it never noticed that anything was wrong (it could have been stopped)
//
// TODO: anyone on the network can send these, so they need a key

#define CLUSTER_PORT 7373
#define CLUSTER_MAGIC 0x534F4642 // "BFOS"
#define CLUSTER_VERSION 1

typedef struct hello_session_s {
	u32 to; // whose machine this is for
	u32 ours; // the number that the sender has for it
	u32 theirs; // and what the sender has heard is theirs (0: nothing yet)
} hello_session;

typedef struct hello_s {
	u32 magic;
	u16 version;
	u16 arch; // cluster_arch
	u32 id; // the sender's. (A machine has a new one each time that it starts)
	u32 count;
	hello_session sessions[];
} hello;

#define HELLO_SESSIONS_MAX ((NET_UDP_WHOLE - sizeof(hello)) / sizeof(hello_session))

// These are in 100ths of a second
#define HELLO_EVERY 200
#define QUIET_AFTER 500 // (it could just be busy, or some packets were lost)
#define DEAD_AFTER 3000 // now it counts as dead, and so does all that it was doing

// machines.c
bool machines_init(void); // choose an id. false: there's no network card yet
bool machines_say_hello(u16 port);
void machines_heard(const hello *h, size_t size, u32 ip);
void machines_check(void); // has anyone been quiet for too long ?
bool machines_get(u32 which, cluster_machine *info); // (0 is us)

#endif
