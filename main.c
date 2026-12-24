//              ---- main.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// we find the other machines that run BFOS on our networks
// and notice when one of them has gone

// (this is for moving processes between them, which NPM is for)

#include "stdio.h"
#include "string.h"
#include "sys/os.h"
#include "auth/auth.h"
#include "net/udp.h"

#include "cluster.h"

// Tell a program about one of the machines
static void answer(cap_id from, const cluster_ask *ask){
	cluster_answer a = { .header = { CLUSTER_MACHINE, sizeof(a) - sizeof(net_packet) }, .which = ask->which };
	a.ok = machines_get(ask->which, &a.machine);
	if(!ipc_reply(from, &a, sizeof(a), NULL, 0)){
		printf("CLUSTER: couldn't answer a program\n");
	}
}

// See if any programs have asked something
static void check_programs(void){
	union {
		net_packet header; // (auth's is the same)
		cluster_ask ask;
		char client[sizeof(auth_packet) + sizeof(auth_service_cap)];
	} p;
	while(1){
		cap_id from = { CAP_ALL };
		const size_t size = ipc_recv(&from, &p, sizeof(p), NULL, 0, false);
		if(size == 0){
			if(from.id == CAP_ALL){
				return;
			}
			cap_destroy(from); // (it's gone, but its cap is ours to free)
		}else if(size == sizeof(p.ask) && p.header.type == CLUSTER_MACHINE){
			answer(from, &p.ask);
		}else if(from.id != auth_get_cap().id || p.header.type != AUTH_SERVICE_CAP){
			printf("CLUSTER: unknown request 0x%x (%u bytes)\n", (unsigned)p.header.type, (unsigned)size);
		} // (or it's a program that can talk to us now)
	}
}

int main(void){
	set_description("CLUSTER");
	if(!auth_init_connect()){
		return 1;
	}
	while(!machines_init()){
		check_programs();
		thread_sleep(1000);
	}
	u16 port;
	while((port = udp_open(CLUSTER_PORT)) == 0){
		printf("CLUSTER: port %u isn't free\n", CLUSTER_PORT);
		thread_sleep(10000);
	}
	u64 last = 0, time;
	while(1){
		static union {
			hello h;
			u8 space[NET_UDP_MAX];
		} p;
		get_time(&time);
		if(time - last >= HELLO_EVERY){
			last = time;
			machines_say_hello(port); // (if there's no address yet, it's for later)
		}
		u32 ip;
		const int size = udp_recv(port, &p, sizeof(p), 20, &ip, NULL);
		if(size >= 0){
			machines_heard(&p.h, size, ip);
		}
		machines_check();
		check_programs();
	}
}
