SOURCES = $(shell find . -name "*.ino" -o -name "*.h")
BUILD_DIR = ./build

ifdef CONFIG
include configs/$(CONFIG).mk
endif

BOARD ?= rp2040

ifeq ($(BOARD),rp2040)
# rp2040 board
FQBN_FLAG =
BOARD_ID = rpipico
BOOT_DRIVE = RPI-RP2

else ifeq ($(BOARD),rp2350)
# rp2350 board, the clone has GPIO29 free
FREQ ?= 240
FQBN_FLAG = --fqbn rp2040:rp2040:rpipico2:flash=4194304_65536,freq=$(FREQ),opt=Optimize3,dbgport=Serial,usbstack=tinyusb
BOARD_ID = rpipico2
BOOT_DRIVE = RP2350
POTS ?= 4

else
$(error BOARD must be rp2040 or rp2350)
endif

CONFIG_FLAGS = $(if $(VOICES),-DMAX_VOICES=$(VOICES)) \
	$(if $(SAMPLE_RATE),-DSAMPLE_RATE=$(SAMPLE_RATE)) \
	$(if $(POTS),-DNUM_POTS=$(POTS)) \
	$(if $(SCREEN),-DUSE_SCREEN=$(SCREEN)) \
	$(if $(POT_SWITCH),-DPOT_SWITCH_PIN=$(POT_SWITCH)) \
	$(if $(DEBUG),-DDEBUG=$(DEBUG))

UF2 = $(BUILD_DIR)/rp2040.rp2040.$(BOARD_ID)/LISA.ino.uf2
IMAGE = $(BUILD_DIR)/LISA-$(or $(CONFIG),$(BOARD))$(if $(filter-out 150,$(FREQ)),-$(FREQ)MHz).uf2
FLAGS_FILE = $(BUILD_DIR)/flags-$(BOARD).txt

.PHONY: all clean upload monitor dbg test FORCE

all: compile

compile: $(IMAGE)

$(IMAGE): $(UF2)
	cp $< $@

$(FLAGS_FILE): FORCE
	@mkdir -p $(BUILD_DIR)
	@echo '$(FQBN_FLAG) $(CONFIG_FLAGS)' | cmp -s - $@ || echo '$(FQBN_FLAG) $(CONFIG_FLAGS)' > $@

$(UF2): $(SOURCES) $(FLAGS_FILE)
	arduino-cli compile $(FQBN_FLAG) --export-binaries --build-property "build.extra_flags=-include \"$(CURDIR)/src/usb_audio.h\" $(CONFIG_FLAGS)"

upload: $(IMAGE)
	-python -c "from nallely.lisa.lisa_pico import Lisa; lisa = Lisa(); lisa.control_change(127, 127); lisa.close()"
	arduino-cli upload $(FQBN_FLAG) --input-file $(IMAGE) -p /run/media/$$USER/$(BOOT_DRIVE)

fulltest: upload test
test:
	python quick-test.py
test%:
	python quick-test.py $*

test-simulator:
	LISA_IMPL=SW python quick-test.py

test%-simulator:
	LISA_IMPL=SW python quick-test.py $*

format: $(SOURCES)
	clang-format -i --style=LLVM $(SOURCES)

clean:
	rm -rf $(BUILD_DIR)
