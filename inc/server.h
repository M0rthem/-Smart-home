#ifndef SERVER_H
#define SERVER_H

#include "devices.h"
#include "serverUdps.h"

#define WHO_S_MSG "WHO S"
#define C_MSG "C"
#define CC_MSG "CC"
#define LC_MSGS "LC"
#define TS_MSGS "TS"
#define SEND_MSG "send"

#define IM_S "{\"ans\": \"Im S\"}"
#define IM_S_SIZE sizeof(IM_S)

typedef enum proto_type
{
    TCP,
    UDP
} proto_type;

int sendDeclare(struct sockaddr_in client);
int unical_cli(struct sockaddr_in client, proto_type proto);
int disconnectionDevice(struct sockaddr_in client, proto_type proto);
int connectionDevice(struct sockaddr_in client, device_type type,
                     char *dev_name, proto_type proto);
int getTypeFromStr(char *str, device_type *type);
int getTemp(struct sockaddr_in client, char *temp);
int recvManager(char *json, struct sockaddr_in client, proto_type proto);
void logg(const char *path, char *str);

#endif