CC     ?= gcc
CFLAGS  = -std=c11 -Wall -Wextra -Werror -O2 -Isrc

.PHONY: test evaluate firmware clean

test:
	mkdir -p build
	$(CC) $(CFLAGS) src/*.c tests/test_ecg.c -o build/test_ecg -lm
	./build/test_ecg

# Downloads about 100 MB of public ECG data on the first run.
evaluate:
	mkdir -p build
	$(CC) $(CFLAGS) src/ecg.c src/biquad.c tools/ecg_stream.c -o build/ecg_stream -lm
	python3 tools/evaluate_mitbih.py build/ecg_stream

firmware:
	cd firmware && idf.py set-target esp32 && idf.py build

clean:
	rm -rf build
