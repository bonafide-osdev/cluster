//              ---- programs.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// What programs ask us: about the machines

#include "stdio.h"
#include "sys/os.h"
#include "auth/auth.h"

#include "cluster.h"

static void tell_machine(cap_id from, const cluster_ask *ask){
	cluster_answer a = { .header = { CLUSTER_MACHINE, sizeof(a) - sizeof(net_packet) }, .which = ask->which };
	a.ok = machines_get(ask->which, &a.machine);
	if(!ipc_reply(from, &a, sizeof(a), NULL, 0)){
		printf("CLUSTER: couldn't answer a program\n");
	}
}

void programs_message(cap_id from, const void *message, size_t size, cap_id cap){
	const net_packet *header = message;
	if(cap.id != 0){
		cap_destroy(cap); // (programs have none for us)
	}
	if(size == sizeof(cluster_ask) && header->type == CLUSTER_MACHINE){
		tell_machine(from, message);
	}else if(!(from.id == auth_get_cap().id && header->type == AUTH_SERVICE_CAP)){ // (one can talk to us now)
		printf("CLUSTER: unknown request 0x%x (%u bytes)\n", (unsigned)header->type, (unsigned)size);
	}
}
