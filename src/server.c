#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <string.h>
#include <jparce.h>
#include <devices.h>
#include <signal.h>
#include <server.h>
#include <sys/poll.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>

device_t devices[MAX_DEVICE] = {0};
int udp_socket = -1;
int shutdown_flag = 0;
char *logfile = "log/server.log";

void sigHandle(int sig)
{
    (void)sig;
    write(1, "\n", 1);
    shutdown_flag = 1;
}

int main()
{
    udp_socket = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    if (udp_socket == -1)
    {
        return -1;
    }
    signal(SIGINT, sigHandle);
    char packet[1024];
    struct sockaddr_in client;
    socklen_t clientLen = sizeof(client);
    struct pollfd fds[1];
    fds[0].fd = udp_socket;
    fds[0].events = POLLIN;

    while (!shutdown_flag)
    {
        if (poll(fds, 1, 0) < 1)
        {
            continue;
        }
        if (recvfrom(udp_socket, packet, sizeof(packet), 0, (struct sockaddr *)&client,
                     &clientLen) == -1)
        {
            return -1;
        }
        struct udphdr *udph;
        struct iphdr *iph;
        char *payload;
        getPacketElements(packet, &iph, &udph, &payload);
        if (ntohs(udph->dest) == SERVER_PORT)
        {
            int payload_len = ntohs(udph->len) - UDP_HDR_LEN;
            char json[MAX_JSON_SIZE + 1];
            if (payload_len > MAX_JSON_SIZE)
            {
                continue; /*very big data in packet*/
            }
            memcpy(json, payload, payload_len);
            json[payload_len] = '\0';
            recvManager(json, *udph, client);
        }
    }
    close(udp_socket);
    return 0;
}

/*отправка клиенту сообщение IM S*/
int sendDeclare(struct sockaddr_in client, int port_cli)
{
    int packet_size = IM_S_SIZE + UDP_HDR_LEN;
    char packet[IM_S_SIZE + UDP_HDR_LEN];
    setDefaultUdp((struct udphdr *)packet, packet_size, port_cli);
    char *ans = packet + sizeof(struct udphdr);
    memcpy(ans, IM_S, IM_S_SIZE);
    if (sendto(udp_socket, &packet, packet_size, 0, (struct sockaddr *)&client, sizeof(client)) == -1)
    {
        return -1;
    }
    logg(logfile, "send IM_S\n");
    return 0;
}

/*Проверяет есть ли уже подключенный клиент*/
int unical_cli(struct sockaddr_in client)
{
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (devices[i].is_connected && memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) == 0)
        {
            return -1;
        }
    }
    return 0;
}

int connectionDevice(struct sockaddr_in client, device_type type, char *dev_name)
{
    if (unical_cli(client))
    {
        return -1;
    }
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (devices[i].is_connected == 0)
        {
            devices[i].is_connected = 1;
            devices[i].type = type;
            devices[i].client = client;
            devices[i].light_mask = -1;
            devices[i].temperature = -1;

            // Сохраняем имя устройства для логов
            strncpy(devices[i].dev_name, dev_name, sizeof(devices[i].dev_name) - 1);
            devices[i].dev_name[sizeof(devices[i].dev_name) - 1] = '\0';

            char log_msg[100];
            const char *type_str = (type == TS) ? "TS" : "LC";
            snprintf(log_msg, sizeof(log_msg), "connect device %s (%s)\n", dev_name, type_str);
            logg(logfile, log_msg);

            return 0;
        }
    }
    return 1; /*Все занято*/
}

int disconnectionDevice(struct sockaddr_in client, char *dev_name)
{
    // Ищем устройство по адресу клиента, независимо от его статуса подключения
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) == 0)
        {
            device_type type = devices[i].type; // сохраняем тип устройства перед очисткой
            devices[i].is_connected = 0;

            char log_msg[100];
            const char *type_str = (type == TS) ? "TS" : "LC";
            snprintf(log_msg, sizeof(log_msg), "disconnect device %s (%s)\n", dev_name, type_str);
            logg(logfile, log_msg);

            return 0;
        }
    }

    char log_msg[100];
    snprintf(log_msg, sizeof(log_msg), "disconnect device %s (TS) (device not found)\n", dev_name);
    logg(logfile, log_msg);

    return -1;
}

int getTypeFromStr(char *str, device_type *type)
{
    if (str == NULL || type == NULL)
    {
        return -1;
    }
    if (!strcmp(LC_MSGS, str))
    {
        *type = LC;
        return 0;
    }
    else if (!strcmp(TS_MSGS, str))
    {
        *type = TS;
        return 0;
    }
    return -1;
}

int getTemp(struct sockaddr_in client, char *temp, char *dev_name)
{
    float temperature = atof(temp);

    for (int i = 0; i != MAX_DEVICE; i++) // ищем устройство по адресу клиента, независимо от его статуса подключения

    {
        if (memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) == 0)
        {
            devices[i].temperature = temperature;

            char log_msg[100];
            snprintf(log_msg, sizeof(log_msg), "get temperature from %s: %.1f\n", dev_name, temperature);
            logg(logfile, log_msg);

            return 0;
        }
    }

    // если не найдено, создаем временную запись для логирования
    char log_msg[100];
    snprintf(log_msg, sizeof(log_msg), "get temperature from %s: %.1f (device not registered)\n", dev_name, temperature);
    logg(logfile, log_msg);

    return -1;
}

int recvManager(char *json, struct udphdr udph, struct sockaddr_in client)
{
    if (parse(json))
    {
        return -1;
    }
    char buffer[256];
    if (jGetVal(json, "ask", buffer) == 0)
    {
        if (strcmp(WHO_S_MSG, buffer) == 0)
        { /*обработка сообщение WHO S*/
            if (sendDeclare(client, ntohs(udph.source)) != 0)
            {
                return -1;
            }
        }
    }
    else if (jGetVal(json, "cmd", buffer) == 0)
    {
        char buff_type[15];
        device_type type;
        if (jGetVal(json, "type", buff_type))
        { /*все пакеты cmd имеют тип читаем его*/
            return -1;
        }
        if (getTypeFromStr(buff_type, &type))
        {
            return -1;
        }

        char dev_name[32];
        if (jGetVal(json, "dev", dev_name) != 0)
        {
            return -1; // Устройство должно иметь имя
        }

        if (strcmp(C_MSG, buffer) == 0)
        {
            connectionDevice(client, type, dev_name);
        }
        else if (strcmp(CC_MSG, buffer) == 0)
        {
            disconnectionDevice(client, dev_name);
        }
        else if (strcmp(SEND_MSG, buffer) == 0)
        {
            if (type == TS)
            {
                char val[15];
                if (jGetVal(json, "val", val) == 0)
                {
                    getTemp(client, val, dev_name);
                }
            }
        }
    }
    return 0;
}

void logg(const char *path, char *str)
{
    if (str == NULL)
    {
        return;
    }
    if (path == NULL)
    {
        write(1, str, strlen(str));
        return;
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (fd == -1)
    {
        return;
    }
    write(fd, str, strlen(str));
    close(fd);
}