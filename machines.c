//              ---- machines.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// The other machines, and whether they're still there

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"
#include "net/udp.h"

#include "cluster.h"

static struct machine *machines = NULL;
static size_t machine_count = 0;
static u32 our_id = 0;
static u32 last_session;

#define IP_FORMAT "%u.%u.%u.%u"
#define IP_PARTS(IP) (unsigned)((IP) >> 24), (unsigned)((IP) >> 16 & 0xFF), (unsigned)((IP) >> 8 & 0xFF), (unsigned)((IP) & 0xFF)

u64 now(void){
	u64 time = 0;
	get_time(&time);
	return time;
}

// Something that no other machine has, nor us the last time that we started
static u32 choose_number(void){
	static u32 n = 2166136261;
	net_device_info info;
	const u64 mix[2] = { now(), __builtin_ia32_rdtsc() };
	for(size_t i = 0; i < sizeof(mix); i++){
		n = (n ^ ((const u8 *)mix)[i]) * 16777619;
	}
	for(u32 d = 0; net_device(d, &info); d++){
		for(size_t i = 0; i < sizeof(info.mac); i++){
			n = (n ^ info.mac[i]) * 16777619;
		}
	}
	return (n == 0 || n == CLUSTER_NOBODY) ? 1 : n;
}

static u32 new_session(void){
	if(++last_session == 0 || last_session >= 0xFFFFFFFE){
		last_session = 1; // (0 is for none, and the kernel doesn't allow those)
	}
	return last_session;
}

bool machines_init(void){
	net_device_info info;
	if(!net_device(0, &info)){
		return false;
	}
	our_id = choose_number();
	last_session = choose_number();
	printf("CLUSTER: this is machine %08x\n", (unsigned)our_id);
	return true;
}

struct machine *machines_next(struct machine *m){
	return (m == NULL) ? machines : m->next;
}

struct machine *machines_find_id(u32 id){
	struct machine *m = machines;
	while(m != NULL && m->id != id){
		m = m->next;
	}
	return m;
}

struct machine *machines_find_cap(cap_id cap){
	struct machine *m = machines;
	while(m != NULL && m->cap.id != cap.id){
		m = m->next;
	}
	return m;
}

u32 machines_our_id(void){
	return our_id;
}

bool machines_is_us(u32 id){
	return our_id != 0 && id == our_id;
}

// What we did for each other is over
static void session_ended(struct machine *m, const char *why){
	if(m->up){
		printf("CLUSTER: machine %08x %s\n", (unsigned)m->id, why);
		m->up = false;
		link_end(m);
	}
	m->ours = new_session();
}

void machines_give_up(struct machine *m, const char *why){
	session_ended(m, why);
}

static void forget(struct machine *m){
	struct machine **p = &machines;
	while(*p != m){
		p = &(*p)->next;
	}
	*p = m->next;
	free(m);
	machine_count--;
}

void machines_say_hello(void){
	static union {
		hello h;
		u8 space[NET_UDP_WHOLE];
	} p;
	p.h = (hello){ .magic = CLUSTER_MAGIC, .version = CLUSTER_VERSION, .arch = CLUSTER_ARCH_OURS, .id = our_id,
		.can_link = (link_cap().id != 0) };
	for(const struct machine *m = machines; m != NULL; m = m->next){
		p.h.sessions[p.h.count++] = (hello_session){ .to = m->id, .ours = m->ours, .theirs = m->theirs };
	}
	packet_send(NET_IP_EVERYONE, &p, sizeof(hello) + p.h.count * sizeof(hello_session)); // (or it's for later)
}

// Is this one of our own addresses ? (If two of our cards are on the same network, we hear ourselves)
static bool is_ours(u32 ip){
	net_device_info info;
	for(u32 d = 0; net_device(d, &info); d++){
		if(info.ip == ip){
			return true;
		}
	}
	return false;
}

static struct machine *add(u32 id, u32 ip){
	struct machine *m = (machine_count < HELLO_SESSIONS_MAX) ? calloc(1, sizeof(struct machine)) : NULL;
	if(m == NULL){
		printf("CLUSTER: there's no room for machine %08x\n", (unsigned)id);
		return NULL;
	}
	m->id = id;
	m->ip = ip;
	m->ours = new_session();
	m->next = machines;
	machines = m;
	machine_count++;
	return m;
}

void machines_heard(const hello *h, size_t size, u32 ip){
	if(size < sizeof(hello) || h->magic != CLUSTER_MAGIC || h->version != CLUSTER_VERSION
			|| h->count != (size - sizeof(hello)) / sizeof(hello_session) || h->id == 0 || is_ours(ip)){
		return;
	}
	if(h->id == our_id){
		while(machines != NULL){
			session_ended(machines, "can't tell us from another one");
			forget(machines);
		}
		our_id = choose_number();
		printf("CLUSTER: another machine has the same id, so this is machine %08x now\n", (unsigned)our_id);
		return;
	}
	struct machine *m = machines_find_id(h->id);
	if(m == NULL && (m = add(h->id, ip)) == NULL){
		return;
	}
	if(m->quiet){
		m->quiet = false;
		m->ip = ip;
		printf("CLUSTER: machine %08x is back\n", (unsigned)m->id);
	}
	m->heard = now();
	m->arch = h->arch;
	m->can_link = h->can_link;
	hello_session s = { 0 }; // (it's 0s if they haven't heard from us, or have given up on us)
	for(u32 i = 0; i < h->count; i++){
		if(h->sessions[i].to == our_id){
			s = h->sessions[i];
		}
	}
	if(m->up && s.ours != m->theirs){
		session_ended(m, "had given up on us");
	}
	m->theirs = s.ours;
	if(!m->up && s.ours != 0 && s.theirs == m->ours){
		m->up = true;
		printf("CLUSTER: found machine %08x at " IP_FORMAT "\n", (unsigned)m->id, IP_PARTS(m->ip));
		link_start(m);
	}
}

void machines_check(void){
	const u64 time = now();
	for(struct machine *m = machines, *next; m != NULL; m = next){
		next = m->next;
		if(time - m->heard >= DEAD_AFTER){
			session_ended(m, "is dead");
			forget(m);
		}else if(time - m->heard >= QUIET_AFTER && !m->quiet){
			m->quiet = true;
			printf("CLUSTER: machine %08x is quiet\n", (unsigned)m->id);
		}
	}
}

bool machines_get(u32 which, cluster_machine *info){
	if(which == 0){
		*info = (cluster_machine){ .id = our_id, .state = cluster_us, .arch = CLUSTER_ARCH_OURS };
		return our_id != 0;
	}
	const struct machine *m = machines;
	while(m != NULL && --which > 0){
		m = m->next;
	}
	if(m == NULL){
		return false;
	}
	*info = (cluster_machine){
		.id = m->id,
		.ip = m->ip,
		.state = m->quiet ? cluster_quiet : (m->up ? cluster_here : cluster_new),
		.arch = m->arch,
		.silence = now() - m->heard,
		// (programs are only for one kind of machine)
		.host = (m->cap.id != 0 && m->arch == CLUSTER_ARCH_OURS) ? m->ours : 0,
	};
	return true;
}
