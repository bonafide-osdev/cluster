//              ---- link.c ----
// this source code (making up part of the CLUSTER engine)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// The kernels talk to each other through us. What one says has to get to the other one, in order
// and only once, whatever the network does. If that can't be done, the machines give up on
// each other, so everything between them has gone: it's never that just some of it has

#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include "sys/os.h"

#include "cluster.h"

static cap_id kernel = { 0 };

#define ALIGN(N) (((N) + 3) & ~(size_t)3)
#define IN_MAX (sizeof(u32) + ALIGN(NET_MESSAGE_MAX) + DATA_MAX)

void link_connect(void){
	kernel = net_connect();
	if(kernel.id == 0){
		printf("CLUSTER: this kernel can't use other machines\n");
	}
}

cap_id link_cap(void){
	return kernel;
}

static void free_packets(struct packet *p){
	while(p != NULL){
		struct packet *next = p->next;
		free(p);
		p = next;
	}
}

void link_start(struct machine *m){
	m->out = NULL;
	m->out_last = 0;
	m->window = 4;
	m->good = m->same = 0;
	m->in_next = 1;
	m->in_size = 0;
	m->answer = false;
	m->cap.id = 0;
	if(kernel.id == 0 || !m->can_link){
		return;
	}
	m->in = malloc(IN_MAX);
	m->cap = (m->in != NULL) ? net_machine_up(m->ours, m->id, machines_our_id()) : (cap_id){ 0 };
	if(m->cap.id == 0){
		machines_give_up(m, "can't be connected to our kernel"); // (and try again)
	}
}

void link_end(struct machine *m){
	if(m->cap.id != 0){
		net_machine_gone(m->ours);
		programs_machine_gone(m);
		cap_destroy(m->cap);
		m->cap.id = 0;
	}
	// (these are all NULL if it never was)
	free_packets(m->out);
	m->out = NULL;
	for(size_t i = 0; i < WINDOW; i++){
		free(m->early[i]);
		m->early[i] = NULL;
	}
	free(m->in);
	m->in = NULL;
}

// Put something at the end of what there is to send
static bool add(struct machine *m, const void *data, size_t size){
	struct packet *last = m->out;
	while(last != NULL && last->next != NULL){
		last = last->next;
	}
	for(const u8 *from = data; size > 0;){
		if(last == NULL || last->full || last->size == DATA_MAX){
			struct packet *p = malloc(sizeof(struct packet) + DATA_MAX);
			if(p == NULL){
				return false;
			}
			*p = (struct packet){ .number = ++m->out_last };
			if(last == NULL){
				m->out = p;
			}else{
				last->next = p;
			}
			last = p;
		}
		const size_t part = (size < DATA_MAX - last->size) ? size : DATA_MAX - last->size;
		memcpy(&last->data[last->size], from, part);
		last->size += part;
		from += part;
		size -= part;
	}
	return true;
}

void link_message(const void *message, size_t size){
	const u32 *which = message, zero = 0;
	struct machine *m = machines_next(NULL);
	while(m != NULL && !(m->up && m->cap.id != 0 && m->ours == *which)){
		m = machines_next(m);
	}
	if(m == NULL || size <= sizeof(u32)){
		return; // (it's just gone, which the kernel knows by now)
	}
	const u32 length = size - sizeof(u32);
	if(!add(m, &length, sizeof(length)) || !add(m, which + 1, length) || !add(m, &zero, ALIGN(length) - length)){
		machines_give_up(m, "has too much waiting for it");
	}
}

// Send a packet, and say which ones we have
static bool send(struct machine *m, struct packet *p){
	static union {
		data_packet d;
		u8 space[NET_UDP_WHOLE];
	} s;
	s.d = (data_packet){ .magic = DATA_MAGIC, .to = m->theirs, .from = m->ours, .next = m->in_next };
	if(p != NULL){
		s.d.number = p->number;
		s.d.size = p->size;
		memcpy(s.d.data, p->data, p->size);
	}
	if(!packet_send(m->ip, &s, sizeof(data_packet) + s.d.size)){
		return false;
	}
	m->answer = false;
	return true;
}

void link_check(void){
	const u64 time = now();
	for(struct machine *m = machines_next(NULL); m != NULL; m = machines_next(m)){
		const u32 patience = m->quiet ? RESEND_QUIET : RESEND_AFTER;
		struct packet *p = m->out;
		if(p != NULL && p->sent != 0 && (time - p->sent >= patience || m->same >= SAME_MAX)){
			p->sent = 0; // it's lost
			m->window = (m->window + 1) / 2;
			m->good = m->same = 0;
		}
		for(size_t i = 0; i < m->window && p != NULL; i++, p = p->next){
			if(p->sent == 0 || time - p->sent >= patience){
				if(!send(m, p)){
					return; // (net's busy, and will say something when it isn't)
				}
				p->sent = time;
				p->full = true;
			}
		}
		if(m->answer){
			send(m, NULL);
		}
	}
}

// Give the kernel what's come, if it's all of something. false: it's wrong
static bool give_messages(struct machine *m){
	size_t used = 0;
	while(m->in_size - used >= sizeof(u32)){
		const u32 length = *(const u32 *)&m->in[used];
		if(length == 0 || length > NET_MESSAGE_MAX){
			return false;
		}
		if(m->in_size - used < sizeof(u32) + ALIGN(length)){
			break;
		}
		if(!net_recv(m->ours, &m->in[used + sizeof(u32)], length)){
			return false;
		}
		used += sizeof(u32) + ALIGN(length);
	}
	m->in_size -= used;
	memmove(m->in, &m->in[used], m->in_size);
	return true;
}

// The next part of the stream
static bool take(struct machine *m, const u8 *data, size_t size){
	memcpy(&m->in[m->in_size], data, size); // (there's room: see IN_MAX)
	m->in_size += size;
	m->in_next++;
	return give_messages(m);
}

void link_heard(const data_packet *d, size_t size){
	if(size < sizeof(data_packet) || d->size != size - sizeof(data_packet) || d->size > DATA_MAX || d->from == 0){
		return;
	}
	struct machine *m = machines_next(NULL);
	while(m != NULL && !(m->ours == d->to && m->theirs == d->from)){
		m = machines_next(m);
	}
	if(m == NULL || !m->up || m->cap.id == 0){
		return; // (it's from an old session, or we don't know that this one's started. It'll be sent again)
	}
	m->heard = now();
	if(m->out != NULL && d->next == m->out->number && d->number == 0){
		m->same++;
	}
	while(m->out != NULL && (int)(d->next - m->out->number) > 0){
		struct packet *had = m->out;
		m->out = had->next;
		free(had);
		m->same = 0;
		if(++m->good >= m->window && m->window < WINDOW){
			m->window++;
			m->good = 0;
		}
	}
	if(d->number == 0){
		return;
	}
	m->answer = true; // (even if we have it already, as they don't know that)
	const u32 ahead = d->number - m->in_next;
	if(ahead >= WINDOW){
		return;
	}
	bool ok = true;
	if(ahead > 0){
		struct packet **early = &m->early[d->number % WINDOW];
		if(*early == NULL && (*early = malloc(sizeof(struct packet) + d->size)) != NULL){
			**early = (struct packet){ .number = d->number, .size = d->size };
			memcpy((*early)->data, d->data, d->size);
		}
		return;
	}
	ok = take(m, d->data, d->size);
	struct packet *p;
	while(ok && (p = m->early[m->in_next % WINDOW]) != NULL){
		m->early[m->in_next % WINDOW] = NULL;
		ok = take(m, p->data, p->size);
		free(p);
	}
	if(!ok){
		machines_give_up(m, "said something that we can't do");
	}
}
