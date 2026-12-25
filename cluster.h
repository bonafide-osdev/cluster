//              ---- cluster.h ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

#ifndef cluster_h
#define cluster_h

#include "sys/types.h"
#include "sys/cap.h"
#include "net/udp.h"
#include "net/cluster.h"

// What the machines send each other. (The numbers have the smallest byte first)
//
// Everyone on their networks gets a hello. Each machine has a session with each other one, which
// both of them have a number for. What two machines do for each other is only for as long as that
// lasts: if either of them gives up on the other, it forgets its number. Then the other one finds
// out when they next hear from each other, even if it never noticed that anything was wrong (it
// could have been stopped)
//
// TODO: anyone on the network can send these, so they need a key: each session would have one,
// that every packet's signed with (see packet.c, which all of them go through)

#define CLUSTER_PORT 7373
#define CLUSTER_MAGIC 0x534F4642 // "BFOS"
#define CLUSTER_VERSION 3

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
	u32 can_link; // can its kernel have connections to other machines ? (NPM can)
	u32 count;
	hello_session sessions[];
} hello;

#define HELLO_SESSIONS_MAX ((NET_UDP_WHOLE - sizeof(hello)) / sizeof(hello_session))

// What the kernels say to each other: a stream of bytes in each direction, that's cut into
// numbered packets. Each one is sent until the other machine says that it has it. In the
// stream there's a u32 before each thing that a kernel says, which is its size (and it's
// made a multiple of 4 bytes)
#define DATA_MAGIC 0x444F4642 // "BFOD"

typedef struct data_packet_s {
	u32 magic;
	u32 to; // the session's number, for the machine that this is for
	u32 from; // and for the sender
	u32 number; // which packet this is, from 1 (0: it has no data)
	u32 next; // the first packet that the sender hasn't had
	u32 size;
	u8 data[];
} data_packet;

#define DATA_MAX (NET_UDP_WHOLE - sizeof(data_packet)) // (bigger ones are split up, and more of those are lost)
#define WINDOW 8 // the most packets that can be sent before the other machine says that it has the first (more could be
// too many for net there, which has 16 KB of them waiting at most)

// These are in 100ths of a second
#define HELLO_EVERY 200
#define QUIET_AFTER 500 // (it could just be busy, or some packets were lost)
#define DEAD_AFTER 3000 // now it counts as dead, and so does all that it was doing
#define SAME_MAX 3 // when it's said this often that it doesn't have a packet, but has got others, that's lost
#define RESEND_AFTER 20 // the other machine hasn't said that it has a packet
#define RESEND_QUIET 100 // (or anything at all, for a while)

struct packet {
	struct packet *next;
	u32 number;
	u64 sent; // when (0: it has to be sent, for the first time or again)
	bool full; // nothing can be added to it, as the other machine could have it already
	u32 size;
	u8 data[]; // (with room for DATA_MAX)
};

struct machine {
	struct machine *next;
	u32 id;
	u32 ip;
	u32 arch;
	bool can_link;
	u32 ours, theirs; // the session's numbers. (The kernel calls this machine what we do)
	bool up; // do we both know them ?
	bool quiet;
	u64 heard; // when they last said something
	cap_id cap; // to its cluster (0: the kernels aren't connected)
	// (link.c) for what the kernels say
	struct packet *out; // what the other machine might not have. (The oldest is first)
	u32 out_last; // the last one's number
	u32 window; // how many of those can be sent for now: fewer if some have been lost, as that's
	u32 good; // most likely because there were too many. And how many haven't been since it changed
	u32 same; // how often it's said that it doesn't have the first
	struct packet *early[WINDOW]; // what came before something that it's after
	u32 in_next; // the number of the next one
	u8 *in; // the part of the stream that isn't a whole message yet
	size_t in_size;
	bool answer; // have we got packets that we haven't said we have ?
};

// machines.c
bool machines_init(void); // choose an id. false: there's no network card yet
void machines_say_hello(void);
void machines_heard(const hello *h, size_t size, u32 ip);
void machines_check(void); // has anyone been quiet for too long ?
bool machines_get(u32 which, cluster_machine *info); // (0 is us)
bool machines_is_us(u32 id);
u32 machines_our_id(void);
struct machine *machines_next(struct machine *m); // (NULL: get the first)
struct machine *machines_find_id(u32 id);
struct machine *machines_find_cap(cap_id cap);
// Something's wrong, so what we did for each other is over
void machines_give_up(struct machine *m, const char *why);
u64 now(void);

// packet.c: the UDP port
bool packet_init(void);
// Send a packet (or not: it can be lost, as with any network). false: there's no room for it yet
bool packet_send(u32 ip, const void *data, size_t size);
// There's a message from net. (from is packet_cap()) Returns the size of the packet that it had,
// or -1
int packet_recv(const void *message, size_t size, const u8 **data, u32 *ip);
void packet_ask(void); // ask for the next one, if we haven't
cap_id packet_cap(void);

// link.c: what the kernels say to each other
void link_connect(void); // to our kernel
cap_id link_cap(void); // what comes from it (0: it can't do this)
void link_message(const void *message, size_t size); // something has
void link_start(struct machine *m); // it's here
void link_end(struct machine *m); // and it's gone
void link_heard(const data_packet *d, size_t size);
void link_check(void); // send what it's time to

// programs.c: what programs ask us, and what clusters ask each other: that's a cluster_name with
// CLUSTER_CONNECT, and this is the answer
#define CLUSTER_CONNECTED 0xC1CD
// (cap came with it. 0: there wasn't one)
void programs_message(cap_id from, const void *message, size_t size, cap_id cap);
void programs_gone(cap_id program);
void programs_machine_gone(const struct machine *m);

#endif
