#ifndef DEEVICES_H
#define DEEVICES_H

#include <sys/socket.h>

#define MAX_DEVICE 10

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


#endif