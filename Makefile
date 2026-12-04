SOURCES = $(shell find . -name "*.ino" -o -name "*.h")
BUILD_DIR = ./build

BOARD ?= rp2040

ifeq ($(BOARD),rp2040)
# rp2040 board
FQBN_FLAG =
BOARD_ID = rpipico
BOOT_DRIVE = RPI-RP2
BOARD_FLAGS =

else ifeq ($(BOARD),rp2350)
# rp2350 board
FQBN_FLAG = --fqbn rp2040:rp2040:rpipico2:flash=4194304_65536,freq=150,opt=Optimize3,dbgport=Serial,usbstack=tinyusb
BOARD_ID = rpipico2
BOOT_DRIVE = RP2350
BOARD_FLAGS = -DHAS_4_POTS=1

else
$(error BOARD must be rp2040 or rp2350)
endif

POTS ?= 1
ifeq ($(POTS),0)
# if no pot (only falshing the board, nothing soldered)
BOARD_FLAGS += -DNO_POTS=1
endif

UF2 = $(BUILD_DIR)/rp2040.rp2040.$(BOARD_ID)/LISA.ino.uf2
IMAGE = $(BUILD_DIR)/LISA-$(BOARD).uf2

.PHONY: all clean upload test

all: compile

compile: $(IMAGE)

$(IMAGE): $(UF2)
	cp $< $@

$(UF2): $(SOURCES)
	arduino-cli compile $(FQBN_FLAG) --export-binaries --build-property "build.extra_flags=-include \"$(CURDIR)/src/usb_audio.h\" $(BOARD_FLAGS)"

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
