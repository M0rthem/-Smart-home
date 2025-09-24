#define _GNU_SOURCE
#include <arpa/inet.h>
#include <ctype.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/tcp.h>
#include <netinet/udp.h>
#include <pthread.h>
#include <server.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <tcp.h>
#include <unistd.h>

#include "devices.h"
#include "jparce.h"
#include "tcp.h"
#include "temperature_sensor.h"

device_t devices_udp[MAX_DEVICE] = {0};
device_t devices_tcp[MAX_DEVICE] = {0};

int udp_socket = -1;
int tcp_socket_sender = -1;
int shutdown_flag = 0;
char *logfile = "log/server.log";

void sigHandle(int sig)
{
    (void)sig;
    write(1, "\n", 1);
    shutdown_flag = 1;
}

// void *accepterTCP(void *arg)
// {
//     (void)arg;
//     int tcp_socket_accepter = socket(AF_INET, SOCK_RAW, IPPROTO_TCP);
//     if (tcp_socket_accepter == -1)
//     {
//         exit(EXIT_FAILURE);
//     }
//     int one = 1;
//     setsockopt(tcp_socket_accepter, IPPROTO_IP, IP_HDRINCL, &one,
//     sizeof(one)); struct sockaddr_in laddr; laddr.sin_addr.s_addr =
//     inet_addr(SERVER_IP); laddr.sin_port = htons(SERVER_PORT_CONN);
//     laddr.sin_family = AF_INET;
//     struct sockaddr_in cli;

//     struct pollfd fd[1];
//     fd[0].fd = tcp_socket_accepter;
//     fd[0].events = POLLIN;

//     while (!shutdown_flag)
//     {
//         if (poll(fd, 1, 20) < 1)
//         {
//             continue;
//         }
//         if (tcpAccept(tcp_socket_accepter, &laddr, &cli))
//         {
//             continue;
//         }
//         char json[MAX_JSON_SIZE + 1];
//         if (tcpRecv(tcp_socket_accepter, json, sizeof(json), &laddr, &cli))
//         {
//             continue;
//         }
//         char buff_type[15];
//         device_type type;
//         if (jGetVal(json, "type", buff_type))
//         { /*все пакеты cmd имеют тип читаем его*/
//             continue;
//         }
//         if (getTypeFromStr(buff_type, &type))
//         {
//             continue;
//         }
//         char dev_name[32];
//         if (jGetVal(json, "dev", dev_name) != 0)
//         {
//             continue;  // Устройство должно иметь имя
//         }
//         char cmd[30];
//         if (jGetVal(json, "cmd", cmd))
//         {
//             continue;
//         }
//         if (strcmp(C_MSG, cmd) == 0)
//         {
//             connectionDevice(cli, type, dev_name, TCP);
//         }
//     }
//     close(tcp_socket_accepter);
//     return NULL;
// }

void *tcp_packet_handler(void *arg)
{
    (void)arg;
    int tcp_socket = socket(AF_INET, SOCK_RAW, IPPROTO_TCP);

    if (tcp_socket == -1) return NULL;

    int one = 1;
    if (setsockopt(tcp_socket, IPPROTO_IP, IP_HDRINCL, &one, sizeof(one)) == -1)
    {
        close(tcp_socket);
        return NULL;
    }

    struct pollfd fds[1];
    fds[0].fd = tcp_socket;
    fds[0].events = POLLIN;

    while (!shutdown_flag)
    {
        if (poll(fds, 1, 100) < 1)
        {
            continue;
        }

        char packet[1024];
        ssize_t len = recv(tcp_socket, packet, sizeof(packet), 0);

        if (len > 0)
        {
            struct iphdr *iph = (struct iphdr *)packet;
            struct tcphdr *tcph = (struct tcphdr *)(packet + (iph->ihl * 4));

            if (ntohs(tcph->dest) != SERVER_PORT)
            {
                continue;
            }
            printf("Ya\n");
            if (tcph && !tcph->ack)
            {
            }
            else if (tcph->psh)
            {
                /*обработка psh*/
            }
            else if (tcph->fin)
            {
                /*обработка конца соединения*/
            }
        }
    }
    return NULL;
}

// int AcceptTCP(struct tcphdr *tcph, struct iphdr *iph) {}

int getLightId(int id, int numberLight)
{
    int id_dev = 0;
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (id_dev == id && devices_tcp[i].is_connected == 1)
        {
            struct sockaddr_in l_addr;
            l_addr.sin_addr.s_addr = inet_addr(SERVER_IP);
            l_addr.sin_port = htons(SERVER_PORT);
            l_addr.sin_family = AF_INET;

            char json[MAX_JSON_SIZE + 1];
            snprintf(json, sizeof(json),
                     "{\"cmd\": \"set_light\", \"id\": %d, \"state\": \"on\"}",
                     numberLight);
            if (tcpSend(tcp_socket_sender, json, strlen(json), &l_addr,
                        &devices_tcp[i].client, MSG))
            {
                return -1;
            }
            printf("Пакет успешно отправлен\n");
            if (tcpRecv(tcp_socket_sender, json, sizeof(json), &l_addr,
                        &(devices_tcp[i].client)))
            {
                return -1;
            }

            printf("%s\n", json);
            if (recvManager(json, devices_tcp[i].client, TCP) == -1)
            {
                return -1;
            }
            return 0;
        }
        else if (id_dev == id && devices_tcp[i].is_connected != 1)
        {
            return -1;
        }
        if (devices_tcp[i].is_connected)
        {
            id_dev++;
        }
    }
    return 0;
}

void *HandlerUDP(void *args)
{
    (void)args;

    char packet[1024];
    struct sockaddr_in client;
    socklen_t clientLen = sizeof(client);
    struct pollfd fds[1];
    fds[0].fd = udp_socket;
    fds[0].events = POLLIN;

    while (!shutdown_flag)
    {
        if (poll(fds, 1, 100) < 1)
        {
            continue;
        }
        if (recvfrom(udp_socket, packet, sizeof(packet), 0,
                     (struct sockaddr *)&client, &clientLen) == -1)
        {
            pthread_exit((void *)-1);
        }
        struct udphdr *udph;
        struct iphdr *iph;
        char *payload;
        getPacketElements(packet, &iph, &udph, &payload);
        if (ntohs(udph->dest) == SERVER_PORT)
        {
            client.sin_port = udph->source;
            int payload_len = ntohs(udph->len) - UDP_HDR_LEN;
            char json[MAX_JSON_SIZE + 1];
            if (payload_len > MAX_JSON_SIZE)
            {
                continue; /*very big data in packet*/
            }
            memcpy(json, payload, payload_len);
            json[payload_len] = '\0';
            recvManager(json, client, UDP);
        }
    }
    pthread_exit((void *)0);
}

int readFromCons()
{
    int index = 0;
    char ch;
    int result = 0;
    int sign = 1;

    while (read(STDIN_FILENO, &ch, 1) == 1)
    {
        if (index == 0 && isspace(ch))
        {
            continue;
        }

        if (index == 0 && ch == '-')
        {
            sign = -1;
            index++;
            continue;
        }

        if (ch >= '0' && ch <= '9')
        {
            result = result * 10 + (ch - '0');
            index++;
        }
        else
        {
            break;
        }
    }

    return result * sign;
}

void printTCPdevices()
{
    int id = 0;
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        char buffer[256];
        if (devices_tcp[i].is_connected != 0)
        {
            snprintf(buffer, sizeof(buffer), "id - %d, name - %s, mask - %d\n",
                     id, devices_tcp[i].dev_name, devices_tcp[i].light_mask);
            write(1, buffer, strlen(buffer));
        }
    }
}

void printUDPdevices()
{
    int id = 0;
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        char buffer[256];
        if (devices_udp[i].is_connected != 0)
        {
            snprintf(buffer, sizeof(buffer), "id - %d, name - %s, temp - %f\n",
                     id, devices_udp[i].dev_name, devices_udp[i].temperature);
            write(1, buffer, strlen(buffer));
        }
    }
}

int main()
{
    udp_socket = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    tcp_socket_sender = socket(AF_INET, SOCK_RAW, IPPROTO_TCP);
    if (udp_socket == -1 || tcp_socket_sender == -1)
    {
        return -1;
    }
    int one = 1;
    setsockopt(tcp_socket_sender, IPPROTO_IP, IP_HDRINCL, &one, sizeof(one));
    signal(SIGINT, sigHandle);
    pthread_t tid_accepter_TCP, tid_handler_udp;
    pthread_create(&tid_accepter_TCP, NULL, tcp_packet_handler, NULL);
    pthread_create(&tid_handler_udp, NULL, HandlerUDP, NULL);

    while (!shutdown_flag)
    {
        write(1, "chose command:\n", 16);
        write(1, "1. Get all TCP devices\n", 24);
        write(1, "2. Get all UDP devices\n", 24);
        write(1, "3. Get mask from light controller\n", 35);
        write(1, "your choiсe: ", 15);
        int choiсe = readFromCons();
        switch (choiсe)
        {
            case 1:
                printTCPdevices();
                break;
            case 2:
                printUDPdevices();
                break;
            case 3:
                printTCPdevices();
                write(1, "choose id: ", 12);
                int id = readFromCons();
                write(1, "choose num light: ", 19);
                int num = readFromCons();
                getLightId(id, num);
                break;
        }
    }

    pthread_cancel(tid_accepter_TCP);
    pthread_join(tid_accepter_TCP, NULL);
    pthread_join(tid_handler_udp, NULL);
    close(udp_socket);
    return 0;
}

/*отправка клиенту сообщение IM S*/
int sendDeclare(struct sockaddr_in client)
{
    int packet_size = IM_S_SIZE + UDP_HDR_LEN;
    char packet[IM_S_SIZE + UDP_HDR_LEN];
    setDefaultUdp((struct udphdr *)packet, packet_size, ntohs(client.sin_port));
    char *ans = packet + sizeof(struct udphdr);
    memcpy(ans, IM_S, IM_S_SIZE);
    if (sendto(udp_socket, &packet, packet_size, 0, (struct sockaddr *)&client,
               sizeof(client)) == -1)
    {
        return -1;
    }
    logg(logfile, "send IM_S\n");
    return 0;
}

/*Проверяет есть ли уже подключенный клиент*/
int unical_cli(struct sockaddr_in client, proto_type proto)
{
    device_t *devices = NULL;
    if (proto == UDP)
    {
        devices = (device_t *)devices_tcp;
    }
    else if (proto == TCP)
    {
        devices = (device_t *)devices_udp;
    }
    else
    {
        return -1;
    }
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (devices[i].is_connected && memcmp(&devices[i].client, &client,
                                              sizeof(struct sockaddr_in)) == 0)
        {
            return -1;
        }
    }
    return 0;
}

int connectionDevice(struct sockaddr_in client, device_type type,
                     char *dev_name, proto_type proto)
{
    if (unical_cli(client, proto))
    {
        return -1;
    }
    device_t *devices = NULL;
    if (proto == TCP)
    {
        devices = (device_t *)devices_tcp;
    }
    else if (proto == UDP)
    {
        devices = (device_t *)devices_udp;
    }
    else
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
            strncpy(devices[i].dev_name, dev_name,
                    sizeof(devices[i].dev_name) - 1);
            devices[i].dev_name[sizeof(devices[i].dev_name) - 1] = '\0';

            char log_msg[100];
            const char *type_str = (type == TS) ? "TS" : "LC";
            snprintf(log_msg, sizeof(log_msg), "connect device %s (%s)\n",
                     dev_name, type_str);
            logg(logfile, log_msg);

            return 0;
        }
    }
    return 1; /*Все занято*/
}

int disconnectionDevice(struct sockaddr_in client, proto_type proto)
{
    // Ищем устройство по адресу клиента, независимо от его статуса
    // подключения

    device_t *devices = NULL;
    if (proto == UDP)
    {
        devices = (device_t *)devices_tcp;
    }
    else if (proto == TCP)
    {
        devices = (device_t *)devices_udp;
    }
    else
    {
        return -1;
    }

    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) ==
            0)
        {
            device_type type =
                devices[i].type;  // сохраняем тип устройства перед очисткой
            devices[i].is_connected = 0;

            char log_msg[100];
            const char *type_str = (type == TS) ? "TS" : "LC";
            snprintf(log_msg, sizeof(log_msg), "disconnect device %s (%s)\n",
                     devices[i].dev_name, type_str);
            logg(logfile, log_msg);

            return 0;
        }
    }

    char log_msg[100] = "disconnect device (TS) (device not found)\n";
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

int getTemp(struct sockaddr_in client, char *temp)
{
    float temperature = atof(temp);

    /* ищем устройство по адресу клиента*/
    for (int i = 0; i != MAX_DEVICE; i++)
    {
        if (memcmp(&devices_udp[i].client, &client,
                   sizeof(struct sockaddr_in)) == 0)
        {
            if (!devices_udp[i].is_connected) /*ус-во не подключенно*/
            {
                continue;
            }
            devices_udp[i].temperature = temperature;

            char log_msg[100];
            snprintf(log_msg, sizeof(log_msg),
                     "get temperature from %s: %.1f\n", devices_udp[i].dev_name,
                     temperature);
            logg(logfile, log_msg);
            return 0;
        }
    }

    /*если не найдено, создаем временную запись для логирования*/
    char log_msg[100] =
        "get temperature from %s: %.1f (device not registered)\n";
    logg(logfile, log_msg);

    return -1;
}

int getLight(struct sockaddr_in client, char *light)
{
    int32_t light_mask;
    if ((light_mask = atoi(light)) == 0)
    {
        return -1;
    }
    /*поиск устройства*/
    for (int i = 0; i != MAX_DEVICE; i++)

    {
        if (memcmp(&devices_tcp[i].client, &client,
                   sizeof(struct sockaddr_in)) == 0)
        {
            if (!devices_tcp[i].is_connected)
            {
                continue;
            }
            devices_tcp[i].light_mask = light_mask;

            char log_msg[100];
            snprintf(log_msg, sizeof(log_msg), "get light mask from %s: %d\n",
                     devices_tcp[i].dev_name, light_mask);
            logg(logfile, log_msg);

            return 0;
        }
    }
    /*если не найдено, создаем временную запись для логирования*/
    char log_msg[100] = "get light mask from %s: %d (device not registered)\n";
    logg(logfile, log_msg);
    return -1;
}

int recvManager(char *json, struct sockaddr_in client, proto_type proto)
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
            if (sendDeclare(client) != 0)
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

        if (strcmp(C_MSG, buffer) == 0)
        {
            char dev_name[32];
            if (jGetVal(json, "dev", dev_name) != 0)
            {
                return -1;  // Устройство должно иметь имя
            }
            connectionDevice(client, type, dev_name, proto);
        }
        else if (strcmp(CC_MSG, buffer) == 0)
        {
            disconnectionDevice(client, proto);
        }
        else if (strcmp(SEND_MSG, buffer) == 0)
        {
            char val[15];
            if (type == TS)
            {
                if (jGetVal(json, "val", val) == 0)
                {
                    getTemp(client, val);
                }
            }
            else if (type == LC)
            {
                if (jGetVal(json, "new_state", val) == 0)
                {
                    getLight(client, val);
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
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND,
                  S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (fd == -1)
    {
        return;
    }
    write(fd, str, strlen(str));
    close(fd);
}