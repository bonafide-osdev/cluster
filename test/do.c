//              ---- do.c ----
// this source code (making up part of the CLUSTER engine's test)
// is copyright 2008 ScottNZ LTD, ALL RIGHTS RESERVED
// this code is covered by the BGL (BFOS Global License)

// Do the steps of the tests

#include "stdio.h"
#include "stdlib.h"
#include "unistd.h"
#include "sys/os.h"
#include "loader/start.h"

#include "test.h"

union message {
	u32 number;
	u8 data[SIZE_MAX_SENT];
};

// (they aren't all the same size)
static size_t message_size(const step *s, u32 number){
	return (s->size <= 4) ? 4 : 4 + (number * 37) % (s->size - 3);
}

static void fill(union message *m, u32 number, size_t size){
	m->number = number;
	for(size_t i = 4; i < size; i++){
		m->data[i] = number * 7 + i;
	}
}

static bool is_right(const union message *m, u32 number, size_t size){
	bool right = (m->number == number);
	for(size_t i = 4; i < size && right; i++){
		right = (m->data[i] == (u8)(number * 7 + i));
	}
	return right;
}

static bool send_all(cap_id to, const step *s, union message *m){
	for(u32 n = s->first; n < s->first + s->count; n++){
		const size_t size = message_size(s, n);
		fill(m, n, size);
		for(int tries = 0; !ipc_reply(to, m, size, NULL, 0); tries++){
			if(tries == 6000){
				return false;
			}
			thread_sleep(10); // (it has to receive some first)
		}
	}
	return true;
}

static bool expect_all(cap_id from, const step *s, union message *m){
	for(u32 n = s->first; n < s->first + s->count; n++){
		const size_t size = message_size(s, n), got = ipc_recv(&from, m, sizeof(*m), NULL, 0, true);
		if(got != size || !is_right(m, n, size)){
			printf("CLUSTERTEST: expected message %u (%u bytes), got %u (%u bytes)\n", (unsigned)n, (unsigned)size,
				(unsigned)m->number, (unsigned)got);
			return false;
		}
	}
	return true;
}

// Run a program that ends straight away, and wait until it has
static bool run_one(cap_id *process){
	char name[] = "showargs", *arguments[] = { name, NULL };
	program p;
	const program_details d = { .name = "/bfos/progs/showargs.bin", .count = 1, .arguments = arguments, .environment = environ,
		.files = "", .directory = "/", .apart = true };
	if(!program_run_with(&d, &p)){
		return false;
	}
	*process = p.process;
	return ipc_recv(&p.process, &p, sizeof(p), NULL, 0, true) == 0;
}

void step_do(places *p, step *s, cap_id *cap){
	union message *m = malloc(sizeof(union message));
	cap_id *place = &p->cap[s->place % PLACES], *other = &p->cap[s->other % PLACES], pair[2];
	const cap_id came = *cap;
	cap_id from = *place;
	cap->id = 0;
	s->ok = false;
	if(m == NULL){
		return;
	}
	switch(s->type){
		case step_echo:
			s->ok = true;
			break;
		case step_send:
			s->ok = send_all(*place, s, m);
			break;
		case step_expect:
			s->ok = expect_all(*place, s, m);
			break;
		case step_part:
			s->ok = (ipc_recv(&from, m, 4, NULL, 0, true) == 4 && m->number == s->first);
			break;
		case step_rest:
			m->number = s->first;
			s->ok = (ipc_recv(&from, &m->data[4], sizeof(*m) - 4, NULL, 0, true) == message_size(s, s->first) - 4
				&& is_right(m, s->first, message_size(s, s->first)));
			break;
		case step_fill:
			for(s->count = 0; s->count < 1000; s->count++){
				const size_t size = message_size(s, s->first + s->count);
				fill(m, s->first + s->count, size);
				if(!ipc_reply(*place, m, size, NULL, 0)){
					s->ok = true;
					break;
				}
			}
			break;
		case step_pair:
			s->ok = create_cap((cap_id){ 0 }, pair);
			*place = pair[0];
			*other = pair[1];
			break;
		case step_put:
			*place = came;
			s->ok = (came.id != 0);
			break;
		case step_get:
			*cap = *place;
			place->id = 0;
			s->ok = (cap->id != 0);
			break;
		case step_give:
			s->ok = ipc_reply(*other, s, sizeof(*s), place, 1);
			place->id = 0;
			break;
		case step_take:
			from = *other;
			s->ok = (ipc_recv(&from, m, sizeof(*m), pair, 2, true) == sizeof(step) && pair[0].id != 0);
			*place = pair[0];
			if(s->count != 0){
				p->cap[s->count % PLACES] = pair[1];
			}
			break;
		case step_create:
			s->ok = create_cap(*other, pair) && ipc_reply(*other, &pair[1], sizeof(cap_id), NULL, 0);
			*place = pair[0];
			break;
		case step_created:
			from = *other;
			s->ok = (ipc_recv(&from, place, sizeof(cap_id), NULL, 0, true) == sizeof(cap_id));
			break;
		case step_close:
			s->ok = cap_destroy(*place);
			place->id = 0;
			break;
		case step_gone:
			s->ok = (ipc_recv(&from, m, sizeof(*m), NULL, 0, true) == 0 && !ipc_reply(*place, m, 4, NULL, 0));
			break;
		case step_sleep:
			s->ok = thread_sleep(s->count);
			break;
		case step_ended:
			s->ok = run_one(place);
			break;
		case step_move:
			s->ok = (s->count != 0) ? move_start((u32[3]){ s->first, s->place, s->size }) : move_stop(&s->count, &s->place, &s->first);
			break;
		case step_die:
			printf("CLUSTERTEST: stopping, as it was asked to\n");
			program_die();
			break;
		default:
			break;
	}
	free(m);
}
