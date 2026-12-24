//              ---- packet.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Our UDP port. (libudp waits for net's answers. We can't, as there can be something from the
// kernel meanwhile, so this talks to net itself: see net/udp.h)

#include "stdio.h"
#include "string.h"
#include "sys/os.h"
#include "auth/auth.h"
#include "net/udp.h"

#include "cluster.h"

#define WAIT 10 // how long net waits for a packet, in 100ths of a second (then we check what it's time for)

static cap_id net_cap = { CAP_ALL };
static u64 asked = 0; // when we last asked for a packet (0: it's been answered)

static bool ask(u32 type, u32 port, u32 wait){
	net_udp_ask a = { .header = { type, sizeof(a) - sizeof(net_packet) }, .port = port, .wait = wait };
	return ipc_reply(net_cap, &a, sizeof(a), NULL, 0);
}

bool packet_init(void){
	net_udp_data answer;
	net_cap = auth_get_service("net");
	if(net_cap.id == CAP_ALL || !ask(NET_UDP_OPEN, CLUSTER_PORT, 0)){
		return false;
	}
	cap_id from = net_cap;
	return ipc_recv(&from, &answer, sizeof(answer), NULL, 0, true) == sizeof(answer) && answer.status == net_udp_ok;
}

cap_id packet_cap(void){
	return net_cap;
}

bool packet_send(u32 ip, const void *data, size_t size){
	static union {
		net_udp_data d;
		u8 space[sizeof(net_udp_data) + NET_UDP_WHOLE];
	} p;
	p.d = (net_udp_data){
		.header = { NET_UDP_SEND, sizeof(net_udp_data) - sizeof(net_packet) + size },
		.port = CLUSTER_PORT,
		.their_ip = ip,
		.their_port = CLUSTER_PORT,
		.length = size,
	};
	memcpy(p.d.data, data, size);
	return ipc_reply(net_cap, &p, sizeof(net_udp_data) + size, NULL, 0);
}

int packet_recv(const void *message, size_t size, const u8 **data, u32 *ip){
	const net_udp_data *d = message;
	if(size < sizeof(net_udp_data) || d->header.type != NET_UDP_RECV || d->length != size - sizeof(net_udp_data)){
		return -1; // (it's sent something)
	}
	asked = 0;
	*data = d->data;
	*ip = d->their_ip;
	return (d->status == net_udp_ok) ? (int)d->length : -1;
}

void packet_ask(void){
	const u64 time = now();
	// (if there was no room for the answer, there won't be one)
	if((asked == 0 || time - asked > WAIT + 200) && ask(NET_UDP_RECV, CLUSTER_PORT, WAIT)){
		asked = time;
	}
}
