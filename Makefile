SDK     ?= $(PS5_PAYLOAD_SDK)
ifeq ($(SDK),)
SDK     := /home/sam/PS5_PayloadSDK
endif
CC      := $(SDK)/bin/prospero-clang
CFLAGS  := -target x86_64-sie-ps5 -O2 -Wall -Wextra -Wno-unused-parameter

OUT     := gta6fm.elf

.PHONY: all clean distclean todo prueba prueba2

all: $(OUT)

# 1. Build overlay ELF (injected into SceShellUI for Now Playing display)
src/svc/shellui_overlay.elf: src/svc/shellui_overlay.c src/svc/shellui_overlay.h
	$(CC) $(CFLAGS) -fPIC -nostartfiles -Wl,-e,_start \
		-o $@ $< -lkernel_sys -lmonosgen-2.0

# 2. Build radio service ELF (speaker output)
src/svc/radio_svc.elf: src/svc/radio_svc.c src/svc/shellui_inject.c src/svc/overlay_elf.S
	@touch src/svc/shellui_overlay.elf
	cd src/svc && $(CC) $(CFLAGS) -DNO_OVERLAY -o radio_svc.elf \
		radio_svc.c shellui_inject.c overlay_elf.S \
		-lkernel_sys -lpthread

# 3. BearSSL (TLS for the Spotify Web API), built once into build/libbearssl.a
BSSL_DIR  := src/third_party/bearssl
BSSL_SRCS := $(shell find $(BSSL_DIR)/src -name '*.c')
BSSL_OBJS := $(patsubst $(BSSL_DIR)/src/%.c,build/bearssl/%.o,$(BSSL_SRCS))
BSSL_LIB  := build/libbearssl.a

build/bearssl/%.o: $(BSSL_DIR)/src/%.c
	@mkdir -p $(dir $@)
	@$(CC) -target x86_64-sie-ps5 -O2 -I$(BSSL_DIR)/inc -I$(BSSL_DIR)/src -c $< -o $@

$(BSSL_LIB): $(BSSL_OBJS)
	$(SDK)/bin/prospero-ar rcs $@ $^

# 4. Spotless (GPL-3.0, unmodified upstream source): separate process launched
#    through the loader, embedded in gta6fm.elf. Same flags as upstream.
SPOTLESS_DIR := src/third_party/spotless
SPOTLESS_ELF := build/Spotless.elf

$(SPOTLESS_ELF): $(wildcard $(SPOTLESS_DIR)/*.c $(SPOTLESS_DIR)/*.h)
	@mkdir -p build
	$(CC) -target x86_64-sie-ps5 -std=c11 -O2 -Wall -Wextra -Werror \
		$(SPOTLESS_DIR)/watcher.c -o $@

# 5. Build main radio player ELF (embeds the service ELF and Spotless)
PLAYER_SRCS := src/player/radio.c src/player/decoders.c src/player/stream.c src/player/game.c \
               src/player/spotify.c src/player/https.c
SVC_SRCS    := src/svc/svc_inject.c src/svc/spotless_launch.c src/svc/extras.c src/svc/firmware.c

$(OUT): $(PLAYER_SRCS) src/player/spotify.h src/player/https.h src/player/trust_anchors.h \
        $(SVC_SRCS) src/svc/radio_svc.elf $(BSSL_LIB) $(SPOTLESS_ELF)
	$(CC) $(CFLAGS) \
		-Isrc/player -Isrc/svc -I$(BSSL_DIR)/inc \
		-DVR_SVC_ELF='"src/svc/radio_svc.elf"' -DVR_SPOTLESS_ELF='"$(SPOTLESS_ELF)"' \
		-o $@ \
		$(PLAYER_SRCS) $(SVC_SRCS) $(BSSL_LIB) \
		-lkernel_sys -lpthread -lkernel \
		-lSceUserService -lSceSystemService

# 6. All-in-one: the same player with ps5debug, the frame generator, the Mod Menu and Miami YTRadio inside
TODO_OUT     := TODO-EN-UNO-V35-PRIVADO.elf
EXTRA_ELFS   := extra/ps5debug.elf extra/ps5debug14.elf extra/framegen.elf extra/menu.elf extra/ytradio.elf

# The ELF loader's own server (GPL-3.0), started when the console's stops answering (src/svc/own_loader.c)
ELFLDR_DIR   := src/third_party/elfldr
ELFLDR_SRCS  := $(addprefix $(ELFLDR_DIR)/,elfldr.c pt.c)
SOCKSRV_ELF  := build/socksrv.elf
$(SOCKSRV_ELF): $(wildcard $(ELFLDR_DIR)/*.c $(ELFLDR_DIR)/*.h)
	@mkdir -p build
	$(CC) -target x86_64-sie-ps5 -Wall -Werror -O1 -o $@ $(addprefix $(ELFLDR_DIR)/,socksrv.c selfldr.c elfldr.c pt.c notify.c uri.c) -lSceSsl -lSceHttp
	$(SDK)/bin/prospero-strip $@

todo: $(TODO_OUT)
$(TODO_OUT): $(OUT) $(EXTRA_ELFS) $(SOCKSRV_ELF) src/svc/own_loader.c src/svc/own_loader.h src/svc/firmware_start.c src/svc/firmware.h src/svc/klock.c src/svc/menu_room.c src/svc/menu_room.h src/svc/menu_given.h src/player/menu_log.h src/player/route.h
	$(CC) $(CFLAGS) \
		-Isrc/player -Isrc/svc -I$(BSSL_DIR)/inc \
		-DVR_SVC_ELF='"src/svc/radio_svc.elf"' -DVR_SPOTLESS_ELF='"$(SPOTLESS_ELF)"' \
		-DVR_EXTRAS -DVR_LAUNCHER -DVR_SOCKSRV_ELF='"$(SOCKSRV_ELF)"' \
		-o $@ \
		$(PLAYER_SRCS) $(SVC_SRCS) src/svc/klock.c src/svc/menu_room.c src/svc/firmware_start.c src/svc/own_loader.c $(ELFLDR_SRCS) $(BSSL_LIB) \
		-Wl,-e,fw_entry \
		-Wl,--wrap=kernel_copyin -Wl,--wrap=kernel_copyout -Wl,--wrap=kernel_dynlib_dlsym -Wl,--wrap=kernel_get_proc -Wl,--wrap=kernel_getlong -Wl,--wrap=kernel_mprotect -Wl,--wrap=kernel_proc_copyin -Wl,--wrap=kernel_proc_copyout -Wl,--wrap=kernel_set_ucred_authid -Wl,--wrap=kernel_set_ucred_caps -Wl,--wrap=mdbg_copyin -Wl,--wrap=mdbg_copyout \
		-lkernel_sys -lpthread -lkernel \
		-lSceUserService -lSceSystemService

# 7. Small test for consoles on firmware 14.xx: no other payload inside, reads only
TEST_OUT := PRUEBA-FIRMWARE.elf
prueba: $(TEST_OUT)
$(TEST_OUT): src/prueba/prueba.c src/svc/firmware.c src/svc/firmware_start.c src/svc/firmware.h src/player/game.c
	$(CC) $(CFLAGS) -Isrc/svc -Isrc/player -DFW_START_ALWAYS -DFW_START_NAME='"Prueba"' -o $@ \
		src/prueba/prueba.c src/svc/firmware.c src/svc/firmware_start.c src/player/game.c \
		-Wl,-e,fw_entry -lkernel_sys

# 8. For testers on 14.xx: the write test and the frame generator, nothing else (NODLL=1 build, native/one/build.sh)
TEST2_OUT := PRUEBA-GENERADOR.elf
prueba2: $(TEST2_OUT)
$(TEST2_OUT): src/prueba/prueba2.c src/svc/firmware.c src/svc/firmware_start.c src/svc/firmware.h src/player/game.c extra/framegen-tester.elf
	$(CC) $(CFLAGS) -Isrc/svc -Isrc/player -DFW_START_ALWAYS -DFW_START_NAME='"Prueba"' -o $@ \
		src/prueba/prueba2.c src/svc/firmware.c src/svc/firmware_start.c src/player/game.c \
		-Wl,-e,fw_entry -lkernel_sys

clean:
	rm -f $(TODO_OUT) $(TEST_OUT) $(TEST2_OUT) $(OUT) src/svc/shellui_overlay.elf src/svc/radio_svc.elf $(SPOTLESS_ELF)

distclean: clean
	rm -rf build

# Send to PS5 (set PS5_IP, default 10.0.0.196, port 9021)
PS5_IP  ?= 10.0.0.196
PS5_PORT ?= 9021

.PHONY: send
send: $(OUT)
	@echo "Sending $(OUT) to $(PS5_IP):$(PS5_PORT)..."
	@python3 -c "\
import socket; \
f=open('$(OUT)','rb'); d=f.read(); f.close(); \
s=socket.socket(socket.AF_INET,socket.SOCK_STREAM); \
s.settimeout(10); s.connect(('$(PS5_IP)',$(PS5_PORT))); \
s.sendall(d); s.shutdown(socket.SHUT_WR); \
print(f'Sent {len(d)} bytes to $(PS5_IP):$(PS5_PORT)'); \
s.close()"
