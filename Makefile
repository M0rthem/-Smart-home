CC = gcc
SRC = ./src
OBJ = ./obj
LIB = ./lib
INC = ./inc
BIN = ./bin

SRCS_SERVER = $(wildcard $(SRC)/server*.c)   
OBJ_SERVER = $(patsubst $(SRC)/%.c,$(OBJ)/%.o,$(SRCS_SERVER)) 

SRCS_JPARCE = $(wildcard $(SRC)/jparce*.c)   
OBJ_JPARCE = $(patsubst $(SRC)/%.c,$(OBJ)/%.o,$(SRCS_JPARCE)) 

SRCS_TEMP_SENSOR = $(wildcard $(SRC)/temperature_sensor.c $(SRC)/broadcast.c)
OBJ_TEMP_SENSOR = $(patsubst $(SRC)/%.c,$(OBJ)/%.o,$(SRCS_TEMP_SENSOR))

SERVER = $(BIN)/server
JPARCE_LIB = $(LIB)/libjparce.a
TEMP_SENSOR = $(BIN)/temperature_sensor

all: $(JPARCE_LIB) $(SERVER) $(TEMP_SENSOR)

$(JPARCE_LIB): $(OBJ_JPARCE)
	ar rcs $@ $^

$(SERVER): $(OBJ_SERVER) $(JPARCE_LIB)
	$(CC) -o $@ $^ 

$(TEMP_SENSOR): $(OBJ_TEMP_SENSOR) $(JPARCE_LIB)
	$(CC) -o $@ $(OBJ_TEMP_SENSOR) -I $(INC)

$(OBJ)/%.o: $(SRC)/%.c
	$(CC) -c $< -o $@ -I $(INC)

clean:
	rm $(OBJ_JPARCE) $(JPARCE_LIB) $(SERVER) $(OBJ_SERVER) $(OBJ_TEMP_SENSOR) $(TEMP_SENSOR)
