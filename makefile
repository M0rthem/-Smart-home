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

SERVER = $(BIN)/server
JPARCE_LIB = $(LIB)/libjparce.a


all: $(JPARCE_LIB) $(SERVER)

$(JPARCE_LIB): $(OBJ_JPARCE)
	ar rcs $@ $^

$(SERVER): $(OBJ_SERVER) $(JPARCE_LIB)
	$(CC) -o $@ $^ 

$(OBJ)/%.o: $(SRC)/%.c
	$(CC) -c $< -o $@ -I $(INC)

clean:
	rm $(OBJ_JPARCE) $(JPARCE_LIB) $(SERVER) $(OBJ_SERVER)