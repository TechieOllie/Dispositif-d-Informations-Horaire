#pragma once

#include <stddef.h>

// A room the planning API knows, with its API id.
typedef struct {
    int id;
    const char *name;  // "A304 - LEPRINCE-RINGUET": building letter, then floor digit
} room_t;

const room_t *room_by_id(int id);

char room_building(const room_t *room);
int room_floor(const room_t *room);

// What the maintenance menu offers, derived from the room list. Each fills
// `out` (sorted, no duplicates) and returns how many entries it wrote.
size_t room_buildings(char *out, size_t max);
size_t room_floors(char building, int *out, size_t max);
size_t rooms_on(char building, int floor, const room_t **out, size_t max);
