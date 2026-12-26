/*
 * NP2A port layer: input queue. Key and mouse events may arrive on any
 * thread; they are queued here and applied to the core at the start of the
 * next frame on the emulation thread.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <os/lock.h>
#include <stdatomic.h>

#include <pccore.h>
#include <keystat.h>
#include <mousemng.h>

enum {
	EV_KEYDOWN = 1,
	EV_KEYUP,
	EV_RELEASEALL
};

#define NP2A_KEYQUEUE	256

typedef struct {
	UINT8 type;
	UINT8 code;
} KEYEVENT;

static os_unfair_lock s_lock = OS_UNFAIR_LOCK_INIT;
static KEYEVENT s_keys[NP2A_KEYQUEUE];
static UINT s_keycount;
static BOOL s_overflow;
static int s_mouse_dx;
static int s_mouse_dy;
static BOOL s_mouse_absolute;
#if defined(NP2A_RS)
static int s_wheel;
static BOOL s_cancel_wheel;
#endif
static UINT16 s_mouse_x, s_mouse_y;
static BOOL s_mouse_left;
static BOOL s_mouse_right;
static BOOL s_mouse_buttons_changed;
/* A trackpad tap can contain both edges between two guest frames.
   Preserve each edge at its own position, coalescing motion only. */
enum { MOUSE_EDGES = 16 };
typedef struct {
	UINT16 x, y;
	BOOL left, right;
} MouseEdge;
static MouseEdge s_edges[MOUSE_EDGES];
static unsigned s_first_edge, s_edge_count;
/* NP2A_LOCK_* bits as of the last frame (np2a_keyboard_locks). */
static _Atomic uint32_t s_locks;

/* The SHIFT, CTRL and GRPH keys that XSHIFT makes latch (keystat.c,
   keystat_down: a press makes the key, the next press breaks it). */
static uint32_t latched_keys(void)
{
	static const struct { UINT8 bit; UINT8 code; uint32_t lock; } keys[] = {
		{1, 0x70, NP2A_LOCK_SHIFT}, {2, 0x74, NP2A_LOCK_CTRL}, {4, 0x73, NP2A_LOCK_GRPH}
	};
	uint32_t locks = 0;
	size_t i;

	for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
		if ((np2cfg.XSHIFT & keys[i].bit) && (keystat.ref[keys[i].code] != NKEYREF_NC)) {
			locks |= keys[i].lock;
		}
	}
	return locks;
}

static void push_key(UINT8 type, UINT8 code)
{
	os_unfair_lock_lock(&s_lock);
	if (s_keycount < NP2A_KEYQUEUE) {
		s_keys[s_keycount].type = type;
		s_keys[s_keycount].code = code;
		s_keycount++;
	} else {
		s_overflow = TRUE;
	}
	os_unfair_lock_unlock(&s_lock);
}

void np2a_input_init(void)
{
	os_unfair_lock_lock(&s_lock);
	s_keycount = 0;
	s_overflow = FALSE;
	s_mouse_dx = 0;
	s_mouse_dy = 0;
	s_mouse_absolute = FALSE;
#if defined(NP2A_RS)
	s_wheel = 0;
	s_cancel_wheel = TRUE;
#endif
	s_mouse_x = s_mouse_y = 0;
	s_mouse_left = FALSE;
	s_mouse_right = FALSE;
	s_mouse_buttons_changed = FALSE;
	s_first_edge = s_edge_count = 0;
	os_unfair_lock_unlock(&s_lock);
	atomic_store(&s_locks, 0);
}

void np2a_input_term(void)
{
	np2a_input_init();
}

void np2a_input_apply(void)
{
	KEYEVENT keys[NP2A_KEYQUEUE];
	UINT count;
	BOOL overflow;
	int dx, dy;
	BOOL absolute;
	UINT16 x, y;
	BOOL left, right, buttons;
	UINT i;

	os_unfair_lock_lock(&s_lock);
	count = s_keycount;
	memcpy(keys, s_keys, count * sizeof(KEYEVENT));
	overflow = s_overflow;
	dx = s_mouse_dx;
	dy = s_mouse_dy;
	absolute = s_mouse_absolute;
	x = s_mouse_x;
	y = s_mouse_y;
	left = s_mouse_left;
	right = s_mouse_right;
	buttons = s_mouse_buttons_changed;
#if defined(NP2A_RS)
	const BOOL cancel_wheel = s_cancel_wheel;
	s_cancel_wheel = FALSE;
	/* Let queued button edges reach their own positions first. */
	const int wheel = s_edge_count ? 0 : s_wheel;
	s_wheel -= wheel;
#endif
	if (s_edge_count) {
		MouseEdge edge = s_edges[s_first_edge];
		s_first_edge = (s_first_edge + 1) % MOUSE_EDGES;
		--s_edge_count;
		x = edge.x;
		y = edge.y;
		left = edge.left;
		right = edge.right;
		buttons = TRUE;
	}
	s_keycount = 0;
	s_overflow = FALSE;
	s_mouse_dx = 0;
	s_mouse_dy = 0;
	s_mouse_buttons_changed = FALSE;
	os_unfair_lock_unlock(&s_lock);

	for (i = 0; i < count; i++) {
		switch (keys[i].type) {
		case EV_KEYDOWN:
			keystat_keydown(keys[i].code);
			break;
		case EV_KEYUP:
			keystat_keyup(keys[i].code);
			break;
		case EV_RELEASEALL:
			keystat_allrelease();
			break;
		default:
			break;
		}
	}
	if (overflow) {
		/* Events were lost; do not leave keys stuck down. */
		keystat_allrelease();
	}
#if defined(NP2A_RS)
	if (cancel_wheel) mousemng_wheel_cancel();
#endif
	mousemng_setabspos(absolute, x, y);
#if defined(NP2A_RS)
	if (wheel) mousemng_scroll(wheel);
#endif
	if (!absolute && (dx || dy)) {
		mousemng_onmove(dx, dy);
	}
	if (buttons) {
		mousemng_setbuttons(left, right);
	}
	atomic_store(&s_locks, latched_keys());
}

uint32_t np2a_keyboard_locks(void)
{
	return atomic_load(&s_locks);
}

/* ---- facade entry points (any thread) ----------------------------------- */

void np2a_key_down(uint8_t pc98_code)
{
	push_key(EV_KEYDOWN, pc98_code);
}

void np2a_key_up(uint8_t pc98_code)
{
	push_key(EV_KEYUP, pc98_code);
}

void np2a_key_release_all(void)
{
	push_key(EV_RELEASEALL, 0);
}

static int clampadd(int a, int32_t b)
{
	long long r = (long long)a + b;
	if (r > 0x7fffffffLL) {
		r = 0x7fffffffLL;
	} else if (r < -0x7fffffffLL) {
		r = -0x7fffffffLL;
	}
	return (int)r;
}

void np2a_mouse_move(int32_t dx, int32_t dy)
{
	os_unfair_lock_lock(&s_lock);
	s_mouse_dx = clampadd(s_mouse_dx, dx);
	s_mouse_dy = clampadd(s_mouse_dy, dy);
	os_unfair_lock_unlock(&s_lock);
}

void np2a_mouse_buttons(bool left, bool right)
{
	os_unfair_lock_lock(&s_lock);
	if (s_mouse_absolute && (left != s_mouse_left || right != s_mouse_right)) {
		/* On overflow discard stale clicks and deliver the current state. */
		if (s_edge_count == MOUSE_EDGES) s_edge_count = 0;
		unsigned index = (s_first_edge + s_edge_count++) % MOUSE_EDGES;
		s_edges[index] = (MouseEdge){s_mouse_x, s_mouse_y, left, right};
	}
	s_mouse_left = left ? TRUE : FALSE;
	s_mouse_right = right ? TRUE : FALSE;
	s_mouse_buttons_changed = TRUE;
	os_unfair_lock_unlock(&s_lock);
}

void np2a_mouse_position(bool available, uint16_t x, uint16_t y)
{
	os_unfair_lock_lock(&s_lock);
	if (s_mouse_absolute && !available) {
#if defined(NP2A_RS)
		s_wheel = 0;
		s_cancel_wheel = TRUE;
#endif
		s_edge_count = 0;
		s_mouse_left = s_mouse_right = FALSE;
		s_mouse_buttons_changed = TRUE;
	}
	s_mouse_absolute = available ? TRUE : FALSE;
	s_mouse_x = available ? x : 0;
	s_mouse_y = available ? y : 0;
	os_unfair_lock_unlock(&s_lock);
}

void np2a_mouse_wheel(int32_t steps)
{
#if defined(NP2A_RS)
	os_unfair_lock_lock(&s_lock);
	if (s_mouse_absolute) s_wheel = clampadd(s_wheel, steps);
	os_unfair_lock_unlock(&s_lock);
#else
	(void)steps;
#endif
}
