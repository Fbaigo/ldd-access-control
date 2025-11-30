CC = gcc
CFLAGS = -Wall -g

SRCS = main.c server/src/server.c server/src/ini_parser.c server/src/data_mgmt.c tiny_http_parser/src/u_http_parser.c
INCS = -I server/inc/ -I tiny_http_parser/inc/ -I driver/
TARGET = main

valgrind:
	$(CC) $(CFLAGS) -O1 $(SRCS) -o $(TARGET) $(INCS)
	valgrind -s --leak-check=full --show-leak-kinds=all --track-origins=yes ./main

sanitizer:
	$(CC) $(CFLAGS) -fsanitize=address -O1 -fno-omit-frame-pointer $(SRCS) -o $(TARGET) $(INCS)
	./main

all: $(TARGET)

$(TARGET):
	$(CC) $(CFLAGS) $(SRCS) -o $(TARGET) $(INCS)

clean:
	rm -f $(TARGET)