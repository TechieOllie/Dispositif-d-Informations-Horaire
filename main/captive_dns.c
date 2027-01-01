#include "captive_dns.h"

#include <stdbool.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"

static const char *TAG = "dns";

#define DNS_PORT    53
#define PACKET_MAX  512  // DNS over UDP
#define HEADER_SIZE 12
#define ANSWER_SIZE 16

static uint32_t s_ip;

size_t captive_dns_reply(uint8_t *packet, size_t len, size_t size, uint32_t ip)
{
    // Header: id, flags, then the question / answer / authority / additional counts.
    if (len < HEADER_SIZE || (packet[2] & 0xF8) != 0 || packet[4] != 0 || packet[5] != 1) {
        return 0;  // a response, not a standard query, or not exactly one question
    }
    size_t pos = HEADER_SIZE;
    while (pos < len && packet[pos] != 0) {
        if (packet[pos] > 63) {
            return 0;  // compressed name: never in a question
        }
        pos += packet[pos] + 1U;
    }
    pos++;  // the name's final zero
    if (pos + 4 > len) {
        return 0;
    }
    const uint8_t *question = packet + pos;  // type, class
    bool ipv4 = question[0] == 0 && question[1] == 1 && question[2] == 0 && question[3] == 1;
    pos += 4;  // what follows (EDNS options) is dropped

    packet[2] = 0x84 | (packet[2] & 0x01);  // response, authoritative; keep "recursion desired"
    packet[3] = 0x80;                       // recursion available, no error
    memset(packet + 6, 0, 6);
    if (!ipv4) {
        return pos;  // no such record (IPv6...): the phone then asks for IPv4
    }
    if (pos + ANSWER_SIZE > size) {
        return 0;
    }
    packet[7] = 1;
    // Name (pointer to the question), type A, class IN, no caching, 4 bytes of address.
    static const uint8_t ANSWER[] = {0xC0, HEADER_SIZE, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4};
    memcpy(packet + pos, ANSWER, sizeof ANSWER);
    memcpy(packet + pos + sizeof ANSWER, &ip, sizeof ip);
    return pos + ANSWER_SIZE;
}

static void dns_task(void *arg)
{
    (void)arg;
    static uint8_t packet[PACKET_MAX];
    const struct sockaddr_in address = {
        .sin_family = AF_INET,
        .sin_port = htons(DNS_PORT),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0 || bind(sock, (const struct sockaddr *)&address, sizeof address) != 0) {
        ESP_LOGE(TAG, "no DNS (errno %d): the setup page won't open by itself", errno);
        if (sock >= 0) {
            close(sock);
        }
        vTaskDelete(NULL);
        return;
    }
    while (true) {
        struct sockaddr_in from;
        socklen_t from_len = sizeof from;
        int len = recvfrom(sock, packet, sizeof packet, 0, (struct sockaddr *)&from, &from_len);
        if (len < 0) {
            vTaskDelay(pdMS_TO_TICKS(100));  // don't spin on an error
            continue;
        }
        size_t reply = captive_dns_reply(packet, (size_t)len, sizeof packet, s_ip);
        if (reply > 0) {
            sendto(sock, packet, reply, 0, (const struct sockaddr *)&from, from_len);
        }
    }
}

void captive_dns_start(uint32_t ip)
{
    s_ip = ip;
    if (xTaskCreate(dns_task, "dns", 3072, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the DNS task");
    }
}
