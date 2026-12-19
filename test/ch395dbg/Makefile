# Builds the relocatable binary build/bin/ch395dbg (copy it in /bin of the sdcard)

CL65     ?= cl65
RELOCBIN ?= ../../../orix-sdk/bin/relocbin.py3
SRC      = src/ch395dbg.c src/delay.s

build/bin/ch395dbg: $(SRC)
	mkdir -p build/bin build/tmp
	$(CL65) -ttelestrat -O -o build/tmp/2048 --start-addr 2048 $(SRC)
	$(CL65) -ttelestrat -O -o build/tmp/2304 --start-addr 2304 $(SRC)
	python3 $(RELOCBIN) -o $@ -2 build/tmp/2048 build/tmp/2304
	rm -f src/*.o

clean:
	rm -rf build

.PHONY: clean
