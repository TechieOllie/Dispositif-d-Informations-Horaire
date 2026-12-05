#include "rooms.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// Room ids of the ESEO planning API (/API-SP/API/planning/salles/<id>).
static const room_t ROOMS[] = {
    {169, "B008/B009 - FERMI-DIRAC"},
    {170, "B008 - FERMI"},
    {172, "B009 - DIRAC"},
    {173, "A107 - TURING"},
    {174, "A108 - BABBAGE"},
    {175, "B005 - EULER"},
    {176, "B006 - WEIERSTRASS"},
    {177, "B108 - TAYLOR"},
    {178, "B111 - RIEMANN"},
    {179, "B113 - PASCAL"},
    {180, "B114 - CAUCHY"},
    {181, "B115 - FOURIER"},
    {182, "B116 - DESCARTES"},
    {183, "B118 - GAUSS"},
    {184, "B404 - RAMANUJAN"},
    {185, "B405 - GALOIS"},
    {186, "A204 - WATT"},
    {187, "A205 - BLONDEL"},
    {188, "A206 - FLOYD"},
    {189, "A207 - HOARE"},
    {190, "A208 - von NEUMANN"},
    {191, "A209 - BOOLE"},
    {192, "B119 - BRAGG"},
    {193, "B204 - BODE"},
    {195, "B209 - VOLTA"},
    {196, "B211 - CARNOT"},
    {197, "B219 - MAXWELL"},
    {198, "B304 - AMPERE"},
    {200, "B305 - FRESNEL"},
    {201, "B306 - MICHELSON"},
    {202, "B308 - FARADAY"},
    {203, "B309 - LAPLACE"},
    {204, "B313 - BRANLY"},
    {205, "B315 - SHAKESPEARE"},
    {206, "A303 - HEISENBERG"},
    {207, "A304 - LEPRINCE-RINGUET"},
    {208, "A305 - SHANNON"},
    {209, "A306 - PLANCK"},
    {210, "A307 - EINSTEIN"},
    {211, "A308 - SCHRODINGER"},
    {212, "A314 - LANDAU"},
    {213, "A315 - NEWTON"},
    {214, "A316 - LANGEVIN"},
    {215, "A401 - BELL"},
    {216, "A402 - BERNOULLI"},
    {217, "A403 - COULOMB"},
    {218, "A404 - CURIE"},
    {219, "A405 - MEITNER"},
    {220, "A411 - BOHR"},
    {222, "A412 - KELVIN"},
    {223, "A413 - GALILEE"},
    {224, "B007 - BROGLIE"},
    {225, "B104 - KEPLER"},
    {226, "B310 - WIENER"},
    {227, "B311 - JOULE"},
    {228, "B312 - SIEMENS"},
    {229, "B314 - EDISON"},
    {230, "B316 - DICKENS"},
    {231, "B317 - TESLA"},
    {232, "C205 - MARCONI"},
    {233, "C206 - LAENNEC"},
    {234, "C207 - KALMAN"},
    {235, "D002 - JEANNETEAU"},
    {236, "DS02 - Auditorium de l'ANJOU"},
    {247, "B205 - NYQUIST"},
    {252, "A401 - BELL - T1"},
    {253, "A401 - BELL - T2"},
    {254, "A402 - BERNOULLI - T1"},
    {255, "A402 - BERNOULLI - T2"},
    {256, "A403 - COULOMB - T1"},
    {257, "A403 - COULOMB - T2"},
    {258, "A404 - CURIE - T1"},
    {259, "A404 - CURIE - T2"},
    {260, "A304 - LEPRINCE-RINGUET - T1"},
    {261, "A304 - LEPRINCE-RINGUET - T2"},
    {262, "A305 - SHANNON - T1"},
    {263, "A305 - SHANNON - T2"},
    {264, "A306 - PLANCK - T1"},
    {265, "A306 - PLANCK - T2"},
    {266, "A307 - EINSTEIN - T1"},
    {267, "A307 - EINSTEIN - T2"},
    {268, "A308 - SCHRODINGER - T1"},
    {269, "A308 - SCHRODINGER - T2"},
    {278, "B309 - LAPLACE - T1"},
    {277, "B309 - LAPLACE - T2"},
};

#define ROOM_COUNT (sizeof ROOMS / sizeof ROOMS[0])

const room_t *room_by_id(int id)
{
    for (size_t i = 0; i < ROOM_COUNT; i++) {
        if (ROOMS[i].id == id) {
            return &ROOMS[i];
        }
    }
    return NULL;
}

char room_building(const room_t *room)
{
    return room->name[0];
}

int room_floor(const room_t *room)
{
    // First digit after the building letter: "B108" -> 1, "DS02" -> 0.
    for (const char *p = room->name + 1; *p; p++) {
        if (isdigit((unsigned char)*p)) {
            return *p - '0';
        }
    }
    return 0;
}

static int cmp_char(const void *a, const void *b)
{
    return *(const char *)a - *(const char *)b;
}

static int cmp_int(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

static int cmp_room(const void *a, const void *b)
{
    return strcmp((*(const room_t *const *)a)->name, (*(const room_t *const *)b)->name);
}

size_t room_buildings(char *out, size_t max)
{
    size_t n = 0;
    for (size_t i = 0; i < ROOM_COUNT; i++) {
        char b = room_building(&ROOMS[i]);
        if (!memchr(out, b, n) && n < max) {
            out[n++] = b;
        }
    }
    qsort(out, n, sizeof *out, cmp_char);
    return n;
}

size_t room_floors(char building, int *out, size_t max)
{
    size_t n = 0;
    for (size_t i = 0; i < ROOM_COUNT; i++) {
        if (room_building(&ROOMS[i]) != building) {
            continue;
        }
        int floor = room_floor(&ROOMS[i]);
        size_t j = 0;
        while (j < n && out[j] != floor) {
            j++;
        }
        if (j == n && n < max) {
            out[n++] = floor;
        }
    }
    qsort(out, n, sizeof *out, cmp_int);
    return n;
}

size_t rooms_on(char building, int floor, const room_t **out, size_t max)
{
    size_t n = 0;
    for (size_t i = 0; i < ROOM_COUNT && n < max; i++) {
        if (room_building(&ROOMS[i]) == building && room_floor(&ROOMS[i]) == floor) {
            out[n++] = &ROOMS[i];
        }
    }
    qsort(out, n, sizeof *out, cmp_room);
    return n;
}
