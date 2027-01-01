#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PLANNING_MAX_COURSES 24
#define PLANNING_TEXT_MAX    96

// Texts are already folded to ASCII for the display font.
typedef struct {
    char label[PLANNING_TEXT_MAX];     // "Libelle"
    char teachers[PLANNING_TEXT_MAX];  // "Professeurs"
    char start[20];                    // "Debut", as "YYYY-MM-DD HH:MM:SS" (local time)
    char end[20];                      // "Fin"
} course_t;

typedef struct {
    char room[64];                           // "Salle"
    course_t courses[PLANNING_MAX_COURSES];  // sorted by start
    size_t count;
    int64_t server_time_us;  // Unix time in µs from "Date", 0 if absent
} planning_t;

// GET the planning of a room. The API answers XML or JSON depending on the
// Accept header; JSON is asked for explicitly. False on network, HTTP or API
// errors (logged), in which case `out` may be partly written.
bool planning_fetch(int room_id, planning_t *out);

// Parse the API's JSON: {"Salle", "Date", "UnixTimeStamp", "Code", "Erreur",
// "LesCours": [{"Debut", "Fin", "Libelle", "Professeurs", ...}]}.
bool planning_parse(const char *json, planning_t *out);

typedef struct {
    const course_t *current;  // happening now, or NULL
    const course_t *next;     // the first one starting later, or NULL
} planning_slots_t;

// `now` is "YYYY-MM-DD HH:MM:SS", or NULL while the clock isn't set: then
// the API's order is trusted, as the original firmware did.
planning_slots_t planning_slots(const planning_t *planning, const char *now);
