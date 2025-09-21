#ifndef SERVER_H
#define SERVER_H

#include "serverUdps.h"
#include "devices.h"

#define SERVER_PORT 2229

#define WHO_S_MSG "WHO S"
#define C_MSG "C"
#define CC_MSG "CC"
#define LC_MSGS "LC"
#define TS_MSGS "TS"
#define SEND_MSG "send"

#define IM_S "{\"ans\": \"Im S\"}"
#define IM_S_SIZE sizeof(IM_S)

#define MAX_JSON_SIZE 512

int sendDeclare(struct sockaddr_in client, int port_cli);
int unical_cli(struct sockaddr_in client);
int disconnectionDevice(struct sockaddr_in client, char *dev_name);
int connectionDevice(struct sockaddr_in client, device_type type, char *dev_name);
int getTypeFromStr(char *str, device_type *type);
int getTemp(struct sockaddr_in client, char *temp, char *dev_name);
int recvManager(char *json, struct udphdr udph, struct sockaddr_in client);
void logg(const char *path, char *str);

#endif