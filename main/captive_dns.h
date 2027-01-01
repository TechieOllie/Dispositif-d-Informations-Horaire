#pragma once

#include <stddef.h>
#include <stdint.h>

// Answers every name with the module's own address, so that a phone joining the
// setup network finds the setup page when it checks for Internet access, and
// opens it by itself. Runs until the next restart or Deep-sleep.
void captive_dns_start(uint32_t ip);  // network byte order

// Turns the query in `packet` (`len` bytes, room for `size`) into its reply.
// Returns the reply's length, or 0 when the packet is not a plain query.
size_t captive_dns_reply(uint8_t *packet, size_t len, size_t size, uint32_t ip);
