SOURCE  = ./source
OBJECTS = ./objects
INCLUDE = ./include
BIN	    = ./bin
OUTPUT  = ./worker_output

CFLAGS = -Wall -Werror -g -I$(INCLUDE)

MANSRC = $(SOURCE)/manager.c $(SOURCE)/worker_queue.c $(SOURCE)/util.c
WRKSRC = $(SOURCE)/worker.c $(SOURCE)/url_list.c $(SOURCE)/util.c

make: $(MANSRC) $(WRKSRC) 
	gcc $(MANSRC) -o sniffer $(CFLAGS)
	gcc $(WRKSRC) -o $(BIN)/worker $(CFLAGS)

clean_bin:
	rm -rf $(BIN)/*

clean_out:
	rm -rf $(OUTPUT)/*

dir:
	mkdir bin
	mkdir worker_output