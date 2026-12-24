//              ---- main.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// we find the other machines that run BFOS on our networks
// and notice when one of them has gone

// and connect our kernel to theirs, so that programs can talk to those on other machines

// (this is for moving processes between them, which NPM is for)

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "auth/auth.h"

#include "cluster.h"

static void heard(const u8 *data, int size, u32 ip){
	if(size >= (int)sizeof(u32) && *(const u32 *)data == DATA_MAGIC){
		link_heard((const data_packet *)data, size);
	}else if(size >= 0){
		machines_heard((const hello *)data, size, ip);
	}
}

// Do what the next message says, waiting for it if block is set. false: there wasn't one
static bool next_message(bool block){
	static union { // (the biggest is what the kernel can say)
		net_packet header;
		u8 space[NET_MESSAGE_MAX];
	} p;
	cap_id from = { CAP_ALL }, cap = { 0 };
	const size_t size = ipc_recv(&from, &p, sizeof(p), &cap, 1, block);
	if(from.id == CAP_ALL){
		return false;
	}
	if(from.id == packet_cap().id || from.id == link_cap().id){
		const u8 *data;
		u32 ip;
		if(size == 0){
			// (when we've gone, the kernel knows that the other machines have)
			printf("CLUSTER: there's no network now, or the kernel's given up on it\n");
			exit(1);
		}else if(from.id == link_cap().id){
			link_message(&p, size);
		}else{
			const int length = packet_recv(&p, size, &data, &ip);
			heard(data, length, ip);
		}
	}else if(size >= sizeof(p.header)){
		programs_message(from, &p, size, cap);
	}else if(size == 0 && machines_find_cap(from) == NULL){
		programs_gone(from);
	}
	return true;
}

// Programs can ask us things while we wait to start
static void answer_programs(u32 ms){
	while(next_message(false)) ;
	thread_sleep(ms);
}

int main(void){
	set_description("CLUSTER");
	if(!auth_init_connect()){
		return 1;
	}
	while(!machines_init()){
		answer_programs(1000);
	}
	while(!packet_init()){
		printf("CLUSTER: port %u isn't free\n", CLUSTER_PORT);
		answer_programs(10000);
	}
	link_connect();
	u64 last = 0;
	while(1){
		if(now() - last >= HELLO_EVERY){
			last = now();
			machines_say_hello();
		}
		machines_check();
		link_check();
		packet_ask(); // (its answer is what gets us here again, if nothing else does)
		next_message(true);
	}
}
