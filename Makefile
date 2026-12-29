Q2_CC ?= clang
Q2_LD ?= ld.lld
CFLAGS ?= -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover
Q2_CFLAGS ?= -O2 -Wall -Wextra -Werror
Q2_FLAGS = --target=mipsel-linux-gnu -march=mips32r2 -mabi=32 -mfp64 -mnan=2008 -mabs=2008 \
	-mno-abicalls -fno-pic -G0 -ffreestanding -fno-builtin -fno-stack-protector \
	-fno-unwind-tables -fno-asynchronous-unwind-tables
OBJECTS = build/app.o build/draw.o build/platform_q2.o
HEADERS = src/app.h src/q2_app_dir_fs.h build/decks.h gen/font.h gen/emoji.h
SHOTS = settings home decks mix ready play correct results winner decks-light
CARD = dist/.charade
FILES = $(addprefix $(CARD)/,q2-charade q2app LICENSE.txt icon.png icon-40.png pane.png)

all: dist/q2-charade.zip

build/decks.h: decks/decks.txt tools/gen_decks.py
	mkdir -p $(@D)
	python3 tools/gen_decks.py $< $@

build/%.o: src/%.c $(HEADERS)
	mkdir -p $(@D)
	$(Q2_CC) $(Q2_FLAGS) $(Q2_CFLAGS) -std=c11 -c $< -o $@

$(CARD)/q2-charade: $(OBJECTS)
	mkdir -p $(@D)
	$(Q2_LD) -m elf32ltsmip -static -e __start -s -z noexecstack -o $@ $^

$(CARD)/q2app: q2app
	mkdir -p $(@D)
	tr -d '\r' < $< > $@

$(CARD)/%: %
	mkdir -p $(@D)
	cp $< $@

dist/q2-charade.zip: $(FILES)
	cd dist && rm -f q2-charade.zip && zip -q -X q2-charade.zip $(patsubst dist/%,%,$^)

build/check: tests/check.c src/app.c src/draw.c $(HEADERS)
	mkdir -p $(@D)
	$(CC) $(CFLAGS) -std=c11 -Isrc -o $@ tests/check.c src/app.c src/draw.c

check: build/check
	./build/check

# README pictures: the game's own renderer. Needs Pillow.
screenshots: build/check
	mkdir -p build/shots docs/screenshots
	./build/check build/shots
	python3 -c "import glob, os; from PIL import Image; \
	[Image.open(p).save('docs/screenshots/' + os.path.basename(p)[:-4] + '.png', optimize=True) for p in glob.glob('build/shots/*.ppm') if os.path.basename(p)[:-4] in '$(SHOTS)'.split()]"

clean:
	rm -rf build dist

.PHONY: all check screenshots clean
