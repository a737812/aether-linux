CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra -Wno-unused-parameter -fstack-protector-strong -D_FORTIFY_SOURCE=2 -Wformat=2
BUILD ?= build
BIN := $(BUILD)

COMMON_UI := common/ui.c common/agp_client.c
RUNTIME_SRC := runtime/avm.c runtime/abc.c runtime/aetrt.c runtime/agp_rt.c runtime/jit_x64.c runtime/jit_arm64.c
APPS := aurora-term aurora-files aurora-store aurora-settings aurora-edit aurora-calc aurora-about aurora-installer aurora-bl aurora-root aurora-browser aurora-audio aurora-sysinstall aurora-login aurora-logs

all: $(BIN)/aetherd $(BIN)/aetherctl $(BIN)/aet $(BIN)/avm $(BIN)/aot $(BIN)/abcc $(BIN)/abcasm \
     $(BIN)/aurora-desktop $(foreach a,$(APPS),$(BIN)/$(a))

$(BIN):
	mkdir -p $(BIN)

$(BIN)/aetherd: init/aetherd.c aet/sha256.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ init/aetherd.c aet/sha256.c
$(BIN)/aetherctl: init/aetherctl.c aet/sha256.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ init/aetherctl.c aet/sha256.c
$(BIN)/aet: aet/aet.c aet/zip.c aet/sha256.c aet/rsa.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ aet/aet.c aet/zip.c aet/sha256.c aet/rsa.c -lz
$(BIN)/avm: $(RUNTIME_SRC) runtime/abc.h runtime/aetrt.h runtime/jit.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ runtime/avm.c runtime/abc.c runtime/aetrt.c runtime/agp_rt.c runtime/jit_x64.c runtime/jit_arm64.c
$(BIN)/aot: runtime/aot.c runtime/abc.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ runtime/aot.c runtime/abc.c
$(BIN)/abcc: runtime/abcc.c runtime/abc.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ runtime/abcc.c runtime/abc.c
$(BIN)/abcasm: runtime/abcasm.c runtime/abc.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ runtime/abcasm.c runtime/abc.c
$(BIN)/aurora-desktop: aurora/aurora-desktop.c aet/sha256.c common/agp.h common/font8x16.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-desktop.c aet/sha256.c

$(BIN)/aurora-term: aurora/aurora-term.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-term.c $(COMMON_UI)
$(BIN)/aurora-files: aurora/aurora-files.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-files.c $(COMMON_UI)
$(BIN)/aurora-store: aurora/aurora-store.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-store.c $(COMMON_UI)
$(BIN)/aurora-settings: aurora/aurora-settings.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-settings.c $(COMMON_UI)
$(BIN)/aurora-edit: aurora/aurora-edit.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-edit.c $(COMMON_UI)
$(BIN)/aurora-calc: aurora/aurora-calc.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-calc.c $(COMMON_UI) -lm
$(BIN)/aurora-about: aurora/aurora-about.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-about.c $(COMMON_UI)
$(BIN)/aurora-installer: aurora/aurora-installer.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-installer.c $(COMMON_UI)
$(BIN)/aurora-bl: aurora/aurora-bl.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-bl.c $(COMMON_UI)
$(BIN)/aurora-root: aurora/aurora-root.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-root.c $(COMMON_UI)
$(BIN)/aurora-sysinstall: aurora/aurora-sysinstall.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-sysinstall.c $(COMMON_UI)
$(BIN)/aurora-audio: aurora/aurora-audio.c | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-audio.c -lm
$(BIN)/aurora-browser: aurora/aurora-browser.c aurora/aurora-js.h aurora/aurora-img.h $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-browser.c $(COMMON_UI) -lm
$(BIN)/aurora-login: aurora/aurora-login.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-login.c $(COMMON_UI)
$(BIN)/aurora-logs: aurora/aurora-logs.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
	$(CC) $(CFLAGS) -o $@ aurora/aurora-logs.c $(COMMON_UI)

clean:
	rm -rf $(BIN)

.PHONY: all clean
