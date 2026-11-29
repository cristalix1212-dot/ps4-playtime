# OrbisPlaytime - reproducible build for the OpenOrbis toolchain.
#
# Linux / GitHub Actions:
#   OO_PS4_TOOLCHAIN=/path/to/ps4/toolchain make dist
# Windows: use .\build.ps1 (it locates clang.exe and ld.lld.exe explicitly).

TITLE       := OrbisPlaytime
VERSION     := 1.00
TITLE_ID    := PLYT00001
CONTENT_ID  := IV0000-PLYT00001_00-PLAYTIME00000000

TC          ?= $(OO_PS4_TOOLCHAIN)
BUILD       := build
DIST        := dist
PLUGIN_DIR  := $(BUILD)/plugin
VIEWER_DIR  := $(BUILD)/viewer
PKG_DIR     := $(BUILD)/pkg

ifeq ($(TC),)
$(error OO_PS4_TOOLCHAIN is not set)
endif

ifeq ($(OS),Windows_NT)
  TOOLS := $(TC)/bin/windows
  EXE   := .exe
else
  UNAME_S := $(shell uname -s)
  ifeq ($(UNAME_S),Darwin)
    TOOLS := $(TC)/bin/macos
  else
    TOOLS := $(TC)/bin/linux
  endif
  EXE   :=
endif

CC          ?= $(shell command -v clang 2>/dev/null || command -v clang-12 2>/dev/null)
LD          ?= $(shell command -v ld.lld 2>/dev/null || command -v ld.lld-12 2>/dev/null)
STRIP       ?= $(shell command -v llvm-strip 2>/dev/null || command -v llvm-strip-12 2>/dev/null || command -v strip 2>/dev/null)
CFLAGS      := --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -Os -mstackrealign \
               -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
               -fvisibility=hidden -isysroot $(TC) -isystem $(TC)/include
CFLAGS      += -Ishared -Iplugin/source -Isdk/include
VIEW_CFLAGS := $(CFLAGS) -Iviewer/source

PLUGIN_SRC := shared/pt_crc.c shared/pt_platform.c shared/pt_sfo.c shared/pt_storage.c \
              plugin/source/pt_config.c plugin/source/pt_session.c plugin/source/main.c \
              sdk/source/GoldHEN.c sdk/source/Syscall.c sdk/crt/crtprx.c
PLUGIN_OBJ := $(patsubst %.c,$(PLUGIN_DIR)/%.o,$(notdir $(PLUGIN_SRC)))
PLUGIN_PRX := $(PLUGIN_DIR)/playtime_tracker.prx

VIEW_SRC   := shared/pt_crc.c shared/pt_platform.c shared/pt_sfo.c shared/pt_storage.c \
              shared/pt_recover.c shared/pt_appdb.c sdk/libjbc/jailbreak.c \
              sdk/libjbc/kernelrw.c sdk/libjbc/utils.c viewer/source/gfx.c \
              viewer/source/install.c viewer/source/ui.c viewer/source/main.c
VIEW_OBJ   := $(patsubst %.c,$(VIEWER_DIR)/%.o,$(notdir $(VIEW_SRC)))
VIEW_EBOOT := $(VIEWER_DIR)/eboot.bin

MODULES    := viewer/sce_module/libc.prx viewer/sce_module/libSceFios2.prx
PKG_NAME   := $(DIST)/$(CONTENT_ID).pkg

.PHONY: all plugin viewer pkg dist clean

all: plugin viewer

plugin: $(PLUGIN_PRX)
viewer: $(VIEW_EBOOT)
pkg: $(PKG_NAME)
dist: pkg

$(PLUGIN_DIR)/%.o: shared/%.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/pt_config.o: plugin/source/pt_config.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/pt_session.o: plugin/source/pt_session.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/main.o: plugin/source/main.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/GoldHEN.o: sdk/source/GoldHEN.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/Syscall.o: sdk/source/Syscall.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<
$(PLUGIN_DIR)/crtprx.o: sdk/crt/crtprx.c | $(PLUGIN_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(PLUGIN_PRX): $(PLUGIN_OBJ)
	$(LD) -m elf_x86_64 -pie --script $(TC)/link.x -e _init --eh-frame-hdr \
		--gc-sections --export-dynamic -L$(TC)/lib -lSceLibcInternal -lkernel -lSceSystemService \
		-o $(PLUGIN_DIR)/playtime_tracker.elf $(PLUGIN_OBJ)
	$(STRIP) --strip-debug $(PLUGIN_DIR)/playtime_tracker.elf
	$(TOOLS)/create-fself$(EXE) -in=$(PLUGIN_DIR)/playtime_tracker.elf \
		-out=$(PLUGIN_DIR)/playtime_tracker.oelf --lib=$@ --paid 0x3800000000000011

$(VIEWER_DIR)/%.o: shared/%.c | $(VIEWER_DIR)
	$(CC) $(VIEW_CFLAGS) -c -o $@ $<
$(VIEWER_DIR)/gfx.o: viewer/source/gfx.c | $(VIEWER_DIR)
	$(CC) $(VIEW_CFLAGS) -c -o $@ $<
$(VIEWER_DIR)/install.o: viewer/source/install.c | $(VIEWER_DIR)
	$(CC) $(VIEW_CFLAGS) -c -o $@ $<
$(VIEWER_DIR)/ui.o: viewer/source/ui.c | $(VIEWER_DIR)
	$(CC) $(VIEW_CFLAGS) -c -o $@ $<
$(VIEWER_DIR)/main.o: viewer/source/main.c | $(VIEWER_DIR)
	$(CC) $(VIEW_CFLAGS) -c -o $@ $<

$(VIEW_EBOOT): $(VIEW_OBJ)
	$(LD) -m elf_x86_64 -pie --script $(TC)/link.x --eh-frame-hdr --gc-sections \
		-L$(TC)/lib -lc -lkernel -lSceVideoOut -lScePad -lSceUserService \
		-o $(VIEWER_DIR)/orbisplaytime.elf $(TC)/lib/crt1.o $(VIEW_OBJ)
	$(STRIP) --strip-debug $(VIEWER_DIR)/orbisplaytime.elf
	$(TOOLS)/create-fself$(EXE) -in=$(VIEWER_DIR)/orbisplaytime.elf \
		-out=$(VIEWER_DIR)/orbisplaytime.oelf --eboot=$@ --paid 0x3800000000000011

$(PKG_NAME): $(PLUGIN_PRX) $(VIEW_EBOOT) viewer/sce_sys/icon0.png viewer/sce_sys/about/right.sprx $(MODULES)
	rm -rf $(PKG_DIR)
	mkdir -p $(PKG_DIR)/sce_sys/about $(PKG_DIR)/sce_module $(PKG_DIR)/assets $(DIST)
	cp $(VIEW_EBOOT) $(PKG_DIR)/eboot.bin
	cp viewer/sce_sys/icon0.png $(PKG_DIR)/sce_sys/icon0.png
	cp viewer/sce_sys/about/right.sprx $(PKG_DIR)/sce_sys/about/right.sprx
	cp viewer/sce_module/libc.prx $(PKG_DIR)/sce_module/libc.prx
	cp viewer/sce_module/libSceFios2.prx $(PKG_DIR)/sce_module/libSceFios2.prx
	cp $(PLUGIN_PRX) $(PKG_DIR)/assets/playtime_tracker.prx
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_new sce_sys/param.sfo
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo APP_TYPE --type Integer --maxsize 4 --value 1
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo APP_VER --type Utf8 --maxsize 8 --value '$(VERSION)'
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo ATTRIBUTE --type Integer --maxsize 4 --value 0
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo CATEGORY --type Utf8 --maxsize 4 --value 'gd'
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo CONTENT_ID --type Utf8 --maxsize 48 --value '$(CONTENT_ID)'
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo DOWNLOAD_DATA_SIZE --type Integer --maxsize 4 --value 0
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo SYSTEM_VER --type Integer --maxsize 4 --value 0
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo TITLE --type Utf8 --maxsize 128 --value '$(TITLE)'
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo TITLE_ID --type Utf8 --maxsize 12 --value '$(TITLE_ID)'
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) sfo_setentry sce_sys/param.sfo VERSION --type Utf8 --maxsize 8 --value '$(VERSION)'
	cd $(PKG_DIR) && $(TOOLS)/create-gp4$(EXE) -out pkg.gp4 --content-id=$(CONTENT_ID) \
		--files "eboot.bin sce_sys/about/right.sprx sce_sys/param.sfo sce_sys/icon0.png sce_module/libc.prx sce_module/libSceFios2.prx assets/playtime_tracker.prx"
	cd $(PKG_DIR) && $(TOOLS)/PkgTool.Core$(EXE) pkg_build pkg.gp4 .
	mv $(PKG_DIR)/$(CONTENT_ID).pkg $@
	cp $@ $(DIST)/OrbisPlaytime.pkg

$(PLUGIN_DIR) $(VIEWER_DIR):
	mkdir -p $@

clean:
	rm -rf $(BUILD) $(DIST)

