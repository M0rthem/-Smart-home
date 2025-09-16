#ifndef NETWORK_UTILS_H
#define NETWORK_UTILS_H

#include <netinet/in.h>
#include <arpa/inet.h>

// Константы
#define SERVER_PORT 12345
#define CLIENT_PORT 54321
#define BROADCAST_ADDR "255.255.255.255"
#define BUFFER_SIZE 1024
#define LOG_FILE "logs/temperature_sensor.log"
#define SERVER_LOG_FILE "logs/server.log"
#define RETRY_DELAY 2
#define SEND_DELAY_MS 500
#define TEMP_MIN 20.0
#define TEMP_MAX 30.0

// Декларации функций
unsigned short checksum(const void *data, int len);
unsigned short udp_checksum(const char *packet, size_t udp_len, in_addr_t src_ip, in_addr_t dst_ip);

#endif