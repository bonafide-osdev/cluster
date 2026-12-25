//              ---- main.c ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Tests connections to programs on other machines: this one, that's running there too. (Start it with
// crash's run.) The first one on each machine does what it's asked to. A second one on one of the
// machines does the tests, with the first ones on one or two others. The first of those is stopped
// by that: when it's been started again, this waits for its machine to be lost

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "extra/threads.h"
#include "auth/auth.h"
#include "net/cluster.h"

#include "test.h"

#define NAME "clustertest"

#define THREADS_MAX 16
static cap_id threads[THREADS_MAX]; // (0 is main's. The others are 0 when they've ended)

void program_die(void){
	for(size_t i = 0; i < THREADS_MAX; i++){
		if(threads[i].id != 0 && threads[i].id != thread_selfid().id){
			thread_destroy(threads[i]);
		}
	}
	thread_destroy_self();
}

// Do what one on another machine asks for
static void serve(void *param){
	const cap_id client = { (u32)(pointer)param };
	places *p = calloc(1, sizeof(places));
	union {
		step s;
		u8 space[SIZE_MAX_SENT];
	} *m = malloc(sizeof(*m));
	size_t size;
	cap_id from = client, cap;
	while(p != NULL && m != NULL && (size = ipc_recv(&from, m, sizeof(*m), &cap, 1, true)) >= sizeof(step)){
		step_do(p, &m->s, &cap);
		if(!ipc_reply(client, m, size, &cap, (cap.id != 0) ? 1 : 0)){
			printf("CLUSTERTEST: couldn't answer\n");
		}
	}
	printf("CLUSTERTEST: whoever asked for tests is gone\n");
	cap_destroy(client);
	free(p);
	free(m);
	for(size_t i = 0; i < THREADS_MAX; i++){
		if(threads[i].id == thread_selfid().id){
			threads[i].id = 0;
		}
	}
}

static bool start(cap_id client){
	size_t i = 1;
	while(i < THREADS_MAX && threads[i].id != 0){
		i++;
	}
	if(i < THREADS_MAX){
		threads[i] = create_thread(serve, (void *)(pointer)client.id, 0x4000);
	}
	return i < THREADS_MAX && threads[i].id != 0;
}

static bool ask(cap_id cluster, void *m, size_t size, cap_id *cap){
	cap_id from = cluster;
	return ipc_reply(cluster, m, size, NULL, 0) && ipc_recv(&from, m, size, cap, (cap != NULL) ? 1 : 0, true) == size;
}

struct other {
	u32 machine;
	cap_id cap;
};

static bool connect(cap_id cluster, struct other *o){
	cluster_name n = { .header = { CLUSTER_CONNECT, sizeof(n) - sizeof(net_packet) }, .machine = o->machine, .name = NAME };
	return ask(cluster, &n, sizeof(n), &o->cap) && n.ok && o->cap.id != 0;
}

// Find the others. Returns how many there are
static size_t find_others(cap_id cluster, u32 *us, struct other *others, size_t max){
	size_t found = 0;
	for(u32 i = 0; found < max; i++){
		union {
			cluster_ask ask;
			cluster_answer answer;
		} m = { .ask = { .header = { CLUSTER_MACHINE, sizeof(cluster_ask) - sizeof(net_packet) }, .which = i } };
		cap_id from = cluster;
		if(!ipc_reply(cluster, &m, sizeof(m.ask), NULL, 0) || ipc_recv(&from, &m, sizeof(m), NULL, 0, true) != sizeof(m.answer)
				|| !m.answer.ok){
			break;
		}
		if(i == 0){
			*us = m.answer.machine.id;
			continue;
		}
		others[found].machine = m.answer.machine.id;
		if(connect(cluster, &others[found])){
			found++;
		}
	}
	return found;
}

static int do_tests(cap_id cluster){
	struct other others[PARTS - 1];
	cap_id caps[PARTS - 1];
	u32 machines[PARTS] = { 0 };
	const size_t count = find_others(cluster, &machines[0], others, PARTS - 1);
	if(count == 0){
		printf("CLUSTERTEST: there are no others\n");
		return 1;
	}
	for(size_t i = 0; i < count; i++){
		caps[i] = others[i].cap;
		machines[i + 1] = others[i].machine;
	}
	printf("CLUSTERTEST: testing with %u other machines\n", (unsigned)count);
	const int wrong = tests_run(caps, machines, count);
	printf("CLUSTERTEST: finished, %d tests failed\n", wrong);
	while(!connect(cluster, &others[0])){
		thread_sleep(1000);
	}
	printf("CLUSTERTEST: waiting for machine %08x to go\n", (unsigned)others[0].machine);
	step s;
	ipc_recv(&others[0].cap, &s, sizeof(s), NULL, 0, true);
	printf("CLUSTERTEST: it's gone\n");
	return 0;
}

int main(void){
	set_description(NAME);
	threads[0] = thread_selfid();
	if(!auth_init_connect()){
		return 1;
	}
	const cap_id cluster = auth_get_service("cluster");
	cluster_name offer = { .header = { CLUSTER_OFFER, sizeof(offer) - sizeof(net_packet) }, .name = NAME };
	if(cluster.id == CAP_ALL || !ask(cluster, &offer, sizeof(offer), NULL)){
		printf("CLUSTERTEST: can't talk to cluster\n");
		return 1;
	}
	if(!offer.ok){ // (there's one here already)
		return do_tests(cluster);
	}
	printf("CLUSTERTEST: ready\n");
	while(1){
		cluster_client c;
		cap_id from = cluster, client;
		const size_t size = ipc_recv(&from, &c, sizeof(c), &client, 1, true);
		if(size == 0){
			printf("CLUSTERTEST: cluster is gone\n");
			return 1;
		}else if(size == sizeof(c) && c.header.type == CLUSTER_CLIENT && client.id != 0 && !start(client)){
			printf("CLUSTERTEST: couldn't start a thread\n");
			cap_destroy(client);
		}
	}
}
