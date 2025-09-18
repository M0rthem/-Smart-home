#include <stdio.h>
#include <sys/socket.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <string.h>
#include "jparce.h"

#include <unistd.h>
#include <stdlib.h>

#define SERVER_PORT 2229
#define UDP_HDR_LEN 8

#define WHO_S_MSG "WHO S"
#define C_MSG "C"
#define CC_MSG "CC"
#define LC_MSGS "LC"
#define TS_MSGS "TS"
#define SEND_MSG "send"

#define IM_S "{\"ans\": \"Im S\"}"
#define IM_S_SIZE sizeof(IM_S)

typedef enum{
  LC, /*Light controller*/
  TS /*Temperature sensor*/
}device_type;

typedef struct device{
  struct sockaddr_in client;
  device_type type;
  float temperature; /*for teprature scan*/
  int light_mask; /*for light controller*/
  char is_connected;
}device_t;

#define MAX_DEVICE 10

device_t devices[MAX_DEVICE] = {0};

/*обрабатывает отделяя все необходимые заголовочники и само сообщение*/
void getPacketElements(char *packet, struct iphdr **iph, struct udphdr **udph,
                       char **payload) {
  *iph = (struct iphdr *)packet;
  int iplen = (*iph)->ihl * 4;
  *udph = (struct udphdr *)(packet + iplen);
  *payload = (char *)(packet + iplen + sizeof(struct udphdr));
}
/*заполняет */
void setDefaultUdp(struct udphdr *udph, int packetSize, int clientPort) {
  udph->source = htons(SERVER_PORT);
  udph->dest = htons(clientPort);
  udph->check = 0;
  udph->len = htons(packetSize);
}

/*отправка клиенту сообщение IM S*/
int sendDeclare(struct sockaddr_in client, int port_cli){
  int sockfd = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
  if(sockfd == -1){
    return -1;
  }
  int packet_size = IM_S_SIZE+UDP_HDR_LEN;
  char packet[IM_S_SIZE+UDP_HDR_LEN];
  setDefaultUdp((struct udphdr *)packet, packet_size, port_cli);
  char *ans = packet + sizeof(struct udphdr);
  memcpy(ans, IM_S, IM_S_SIZE);
  if(sendto(sockfd, &packet, packet_size, 0, (struct sockaddr *)&client, sizeof(client))==-1){
    return -1;
  }
  close(sockfd);
  return 0;
}

/*Проверяет есть ли уже подключенный клиент*/
int unical_cli(struct sockaddr_in client){
  for(int i =0; i != MAX_DEVICE; i++){
    if(devices[i].is_connected && memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) == 0){
      return -1;
    }
  }
  return 0;
}

int connectionDevice(struct sockaddr_in client, device_type type){
  if(unical_cli(client)){
    return -1;
  }
  for(int i =0; i != MAX_DEVICE; i++){
    if(devices[i].is_connected == 0){
      devices[i].is_connected = 1;
      devices[i].type = type;
      devices[i].client = client;
      devices[i].light_mask = -1;
      devices[i].temperature = -1;
      return 0;
    }
  }
  return 1; /*Все занято*/
}

int disconnectionDevice(struct sockaddr_in client){
  for(int i = 0; i != MAX_DEVICE; i++){
    if(memcmp(&devices[i].client, &client, sizeof(struct sockaddr_in)) == 0){
      devices[i].is_connected = 0;
      return 0;
    }
  }
  return -1; /*таково устройства на сервере не было*/
}

int getTypeFromStr(char *str, device_type *type){
  if(str == NULL || type == NULL){
    return -1;
  }
  if(!strcmp(LC_MSGS, str)){
        *type = LC;
        return 0;
  }else if(!strcmp(TS_MSGS, str)){
    *type = TS;
    return 0;
  }
  return -1;
}

int recvManager(char *json, struct udphdr udph, struct sockaddr_in client){
  if(parse(json)){
    return -1;
  }
  char buffer[256];
  if(jGetVal(json, "ask", buffer) == 0){
    if(strcmp(WHO_S_MSG, buffer) == 0){ /*обработка сообщение WHO S*/
      if(sendDeclare(client, ntohs(udph.source)) != 0){
      return -1;
      }
    }
  }else if(jGetVal(json, "cmd", buffer) == 0){
    char buff_type[15];
    device_type type;
    if(jGetVal(json, "type", buff_type)){ /*все пакеты cmd имеют тип читаем его*/
      return -1;
    }
    if(getTypeFromStr(buff_type, &type)){
      return -1;
    }
    if(strcmp(C_MSG, buffer) == 0){ 
      connectionDevice(client, type);      
    }else if(strcmp(CC_MSG, buffer) == 0){
      disconnectionDevice(client);
    }
  }
  return 0;
}


int main(){
    int udp_sock_fd = socket(AF_INET, SOCK_RAW, IPPROTO_UDP);
    char packet[1024];
    struct sockaddr_in client;
    socklen_t clientLen = sizeof(client);
    
    while(1){
        if (recvfrom(udp_sock_fd, packet, sizeof(packet), 0, (struct sockaddr *)&client,
                     &clientLen) == -1) {
          printf("Err with rec msg\n");
          return -1;
        }
        struct udphdr *udph;
        struct iphdr *iph;
        char *payload;
        getPacketElements(packet, &iph, &udph, &payload);
        if(ntohs(udph->dest) == SERVER_PORT){
          int payload_len = ntohs(udph->len) - UDP_HDR_LEN;
          char json[512];
          memcpy(json, payload, payload_len);
          json[payload_len] = '\0';
          if(recvManager(json, *udph, client)){
            return -1;
          }
        }
    }

}