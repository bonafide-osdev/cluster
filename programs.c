//              ---- programs.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// What programs ask us: about the machines, and for caps to programs on them. For that, the
// clusters ask each other, with the cap that their kernels gave them (see net_machine_up)
//
// TODO: any program can ask for any that's offered, whoever's logged in. What's offered should
// be able to say who for, once machines can tell who they're talking to

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "auth/auth.h"

#include "cluster.h"

// A program that others can ask for
struct offer {
	struct offer *next;
	cap_id program;
	char name[CLUSTER_NAME_MAX];
};

// A program that's waiting for a cap from another machine
struct waiting {
	struct waiting *next;
	u32 uid; // what we call this
	cap_id program;
	u32 machine; // which one it asked for
	cluster_name question;
};

static struct offer *offers = NULL;
static struct waiting *waiting = NULL;

static void answer(cap_id to, void *message, size_t size, cap_id cap){
	if(!ipc_reply(to, message, size, &cap, (cap.id != 0) ? 1 : 0)){
		printf("CLUSTER: couldn't answer a program\n");
		if(cap.id != 0){
			cap_destroy(cap);
		}
	}
}

static struct offer *find_offer(const char *name){
	struct offer *o = offers;
	while(o != NULL && strcmp(o->name, name) != 0){
		o = o->next;
	}
	return o;
}

static bool add_offer(cap_id from, const char *name){
	struct offer *o = (name[0] != '\0' && find_offer(name) == NULL) ? malloc(sizeof(struct offer)) : NULL;
	if(o == NULL){
		return false;
	}
	*o = (struct offer){ .next = offers, .program = from };
	strcpy(o->name, name);
	offers = o;
	printf("CLUSTER: '%s' is for any machine\n", name);
	return true;
}

// Get a new cap to a program on this machine, for one on that machine. (0: there isn't one)
static cap_id connect(const char *name, u32 machine){
	const struct offer *o = find_offer(name);
	cap_id caps[2];
	// (both ends are ours at first. If the program made one, we could have to wait: it can be on another
	// machine itself, which nothing can talk to while we do)
	if(o == NULL || !create_cap((cap_id){ 0 }, caps)){
		return (cap_id){ 0 };
	}
	cluster_client c = {
		.header = { CLUSTER_CLIENT, sizeof(c) - sizeof(net_packet) },
		.machine = machine,
	};
	if(!ipc_reply(o->program, &c, sizeof(c), &caps[1], 1)){
		cap_destroy(caps[0]);
		cap_destroy(caps[1]);
		return (cap_id){ 0 };
	}
	return caps[0];
}

// (false: it can't be asked)
static bool ask_machine(cap_id from, const cluster_name *n){
	static u32 last_uid = 0;
	const struct machine *m = machines_find_id(n->machine);
	struct waiting *w = (m != NULL && m->cap.id != 0) ? malloc(sizeof(struct waiting)) : NULL;
	if(w == NULL){
		return false;
	}
	*w = (struct waiting){ .next = waiting, .uid = ++last_uid, .program = from, .machine = n->machine, .question = *n };
	cluster_name q = *n;
	q.uid = w->uid;
	if(!ipc_reply(m->cap, &q, sizeof(q), NULL, 0)){
		free(w);
		return false;
	}
	waiting = w;
	return true;
}

// Something from the cluster on another machine
static void machine_message(const struct machine *m, cluster_name *n, cap_id cap){
	if(n->header.type == CLUSTER_CONNECT){ // (to a program here)
		if(cap.id != 0){
			cap_destroy(cap);
		}
		cap = connect(n->name, m->id);
		n->header.type = CLUSTER_CONNECTED;
		n->ok = (cap.id != 0);
		answer(m->cap, n, sizeof(*n), cap);
		return;
	}
	struct waiting **p = &waiting;
	while(*p != NULL && (*p)->uid != n->uid){
		p = &(*p)->next;
	}
	struct waiting *w = *p;
	if(w == NULL){ // (whoever asked has gone)
		if(cap.id != 0){
			cap_destroy(cap);
		}
		return;
	}
	*p = w->next;
	w->question.ok = (cap.id != 0);
	answer(w->program, &w->question, sizeof(w->question), cap);
	free(w);
}

static void tell_machine(cap_id from, const cluster_ask *ask){
	cluster_answer a = { .header = { CLUSTER_MACHINE, sizeof(a) - sizeof(net_packet) }, .which = ask->which };
	a.ok = machines_get(ask->which, &a.machine);
	answer(from, &a, sizeof(a), (cap_id){ 0 });
}

void programs_message(cap_id from, const void *message, size_t size, cap_id cap){
	const net_packet *header = message;
	const struct machine *m = machines_find_cap(from);
	cluster_name n;
	if(size == sizeof(n)){
		memcpy(&n, message, sizeof(n));
		n.name[CLUSTER_NAME_MAX - 1] = '\0';
	}
	if(m != NULL && size == sizeof(n) && (header->type == CLUSTER_CONNECT || header->type == CLUSTER_CONNECTED)){
		machine_message(m, &n, cap);
		return;
	}
	if(cap.id != 0){
		cap_destroy(cap); // (programs have none for us)
	}
	if(size == sizeof(cluster_ask) && header->type == CLUSTER_MACHINE){
		tell_machine(from, message);
	}else if(size == sizeof(n) && header->type == CLUSTER_OFFER){
		n.ok = add_offer(from, n.name);
		answer(from, &n, sizeof(n), (cap_id){ 0 });
	}else if(size == sizeof(n) && header->type == CLUSTER_CONNECT){
		n.ok = 0;
		if(machines_is_us(n.machine) || !ask_machine(from, &n)){
			const cap_id ours = machines_is_us(n.machine) ? connect(n.name, n.machine) : (cap_id){ 0 };
			n.ok = (ours.id != 0);
			answer(from, &n, sizeof(n), ours);
		}
	}else if(!(from.id == auth_get_cap().id && header->type == AUTH_SERVICE_CAP)){ // (one can talk to us now)
		printf("CLUSTER: unknown request 0x%x (%u bytes)\n", (unsigned)header->type, (unsigned)size);
	}
}

void programs_gone(cap_id program){
	for(struct offer **p = &offers; *p != NULL;){
		struct offer *o = *p;
		if(o->program.id == program.id){
			*p = o->next;
			free(o);
		}else{
			p = &o->next;
		}
	}
	for(struct waiting **p = &waiting; *p != NULL;){
		struct waiting *w = *p;
		if(w->program.id == program.id){
			*p = w->next;
			free(w);
		}else{
			p = &w->next;
		}
	}
	cap_destroy(program);
}

void programs_machine_gone(const struct machine *m){
	for(struct waiting **p = &waiting; *p != NULL;){
		struct waiting *w = *p;
		if(w->machine == m->id){
			*p = w->next;
			w->question.ok = 0;
			answer(w->program, &w->question, sizeof(w->question), (cap_id){ 0 });
			free(w);
		}else{
			p = &w->next;
		}
	}
}
