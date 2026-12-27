# SPDX-License-Identifier: GPL-2.0-only
# Builds kaiHEN with the Switch 2 devkit:
#   ro/build/main                 RO
#   hen/build/main                HEN
#   bootstrap/build/bootstrap.bin the native bootstrap
#   attach/build/subsdk           the attach module that LayeredFS adds to games
#   libkaihen/build/            the homebrew API library the devkit ships
#   reload/kaihen-reload.nro      kaiHEN Reloader, a homebrew app
#
#   make                     with an installed devkit ($DEVKITPRO/libounce)
#   make LIBOUNCE=DIR     with a libounce build (a checkout's nx folder,
#                            after `make SWITCH2=1 lib/libounce_core.a` there)
# The Dockerfile runs this in the devkit's image.
DEVKITPRO ?= /opt/devkitpro
LIBOUNCE ?= $(DEVKITPRO)/libounce
export DEVKITPRO LIBOUNCE

COMPONENTS := libkaihen ro hen bootstrap attach reload

all: $(COMPONENTS)

$(COMPONENTS):
	$(MAKE) -C $@

# make sdout: everything a console needs, laid out as the SD card's root, so the
# contents of sdout/ can be copied straight onto the card (merging with what is
# there), built natively with the installed devkit (no Docker):
#   kaihen/bin/ro/main, kaihen/bin/hen/main, kaihen/bin/attach/subsdk
#                          built here
#   kaihen/bin/game/main   nx-hbloader, at the commit the Dockerfile pins, with
#                          release/patches/hbloader-*.patch applied (fetched and
#                          built once, into build/release/nx-hbloader)
#   kaihen/bootstrap.bin   the native bootstrap, which Civ-Autoloader reads
#   switch/kaihen-reload/  kaiHEN Reloader
#   kaihen/plugins/nx-ovlloader/, switch/.overlays/, switch/Ultrahand-Reload/,
#   config/ultrahand/      Ultrahand and the plugin that runs it, at the commits
#                          the Dockerfile pins (release/Makefile, ultrahand)
# and, from the kaiHEN release zip BASE_ZIP (downloaded once from BASE_URL into
# build/release/, or a local file: make sdout BASE_ZIP=path/to/kaiHEN.zip):
#   hbmenu.nro, switch/ounceshell/ounceshell.nro
#   kaihen/lib/            the shared libraries of dynamically linked programs
#   kaihen/system.json     those libraries, with their versions and SHA-256,
#                          with SDOUT_VERSION as kaiHEN's version
#   kaihen/licenses/       the zip's licenses/
# Those are not built here: hbmenu and OunceShell need devkitPro's Switch portlibs
# (libconfig, freetype, SDL2 ...) and the libraries come from the devkit's packages,
# which the release build (release/Makefile, run by the Dockerfile) has.
SDOUT ?= sdout
# The Chlorine app reads ".chlorine" as: this kaiHEN serves mods to system
# programs, so its creport works. This tree does.
SDOUT_VERSION ?= $(shell date +%Y%m%d).chlorine
HBLOADER_URL ?= $(shell sed -n 's/^ARG HBLOADER_URL=//p' Dockerfile)
HBLOADER_COMMIT ?= $(shell sed -n 's/^ARG HBLOADER_COMMIT=//p' Dockerfile)
HBLOADER_MAIN := build/release/nx-hbloader/build/clean/main
BASE_VERSION ?= 20261201.1
BASE_URL ?= https://github.com/ouncebrew/kaihen/releases/download/$(BASE_VERSION)/kaiHEN-$(BASE_VERSION).zip
BASE_ZIP ?= build/release/kaiHEN-$(BASE_VERSION).zip
BASE_DIR := build/release/base

# hbloader is rebuilt when one of kaiHEN's patches to it changes (release/Makefile).
$(HBLOADER_MAIN): $(wildcard release/patches/hbloader-*.patch) | libkaihen
	$(MAKE) -f release/Makefile $(HBLOADER_MAIN) \
		HBLOADER_URL=$(HBLOADER_URL) HBLOADER_COMMIT=$(HBLOADER_COMMIT)

build/release/kaiHEN-%.zip:
	mkdir -p $(dir $@)
	curl -fL --retry 3 -o $@.part $(BASE_URL)
	mv $@.part $@

sdout: all $(HBLOADER_MAIN) $(BASE_ZIP)
	rm -rf $(SDOUT) $(BASE_DIR)
	mkdir -p $(BASE_DIR)
	unzip -q $(BASE_ZIP) -d $(BASE_DIR)
	test -f $(BASE_DIR)/sdcard/hbmenu.nro && test -d $(BASE_DIR)/sdcard/kaihen/lib || \
		{ echo "$(BASE_ZIP) is not a kaiHEN release zip (no sdcard/hbmenu.nro, sdcard/kaihen/lib)"; exit 1; }
	mkdir -p $(SDOUT)
	cp -R $(BASE_DIR)/sdcard/. $(SDOUT)/
	cp -R $(BASE_DIR)/licenses $(SDOUT)/kaihen/licenses
	mkdir -p $(SDOUT)/kaihen/bin/ro $(SDOUT)/kaihen/bin/hen $(SDOUT)/kaihen/bin/attach \
		$(SDOUT)/kaihen/bin/game
	cp ro/build/main $(SDOUT)/kaihen/bin/ro/main
	cp hen/build/main $(SDOUT)/kaihen/bin/hen/main
	cp attach/build/subsdk_fps $(SDOUT)/kaihen/bin/attach/subsdk
	cp attach/build/subsdk $(SDOUT)/kaihen/bin/attach/subsdk_cpu
	cp attach/build/subsdk_fps $(SDOUT)/kaihen/bin/attach/subsdk_fps
	cp $(HBLOADER_MAIN) $(SDOUT)/kaihen/bin/game/main
	cp bootstrap/build/bootstrap.bin $(SDOUT)/kaihen/bootstrap.bin
	mkdir -p $(SDOUT)/switch/kaihen-reload
	cp reload/kaihen-reload.nro $(SDOUT)/switch/kaihen-reload/kaihen-reload.nro
	sed '2s/"version": "[^"]*"/"version": "$(SDOUT_VERSION)"/' \
		$(BASE_DIR)/sdcard/kaihen/system.json > $(SDOUT)/kaihen/system.json
	$(MAKE) -f release/Makefile ultrahand
	cp -R build/release/ultrahand-sdcard/. $(SDOUT)/
	cp build/release/ultrahand/LICENSE $(SDOUT)/kaihen/licenses/ultrahand-GPL-2.0.txt
	cp build/release/ultrahand/SUB_LICENSE $(SDOUT)/kaihen/licenses/ultrahand-CC-BY-4.0.txt
	cp build/release/ultrahand/lib/libultrahand/LICENSE $(SDOUT)/kaihen/licenses/libultrahand-GPL-2.0.txt
	cp build/release/ultrahand/lib/libultrahand/SUB_LICENSE $(SDOUT)/kaihen/licenses/libultrahand-CC-BY-4.0.txt
	cp build/release/nx-ovlloader/LICENSE.md $(SDOUT)/kaihen/licenses/nx-ovlloader-ISC.md
	cp -R $(DEVKITPRO)/portlibs/switch/licenses/switch-mbedtls $(SDOUT)/kaihen/licenses/mbedtls
	cp release/licenses/curl.txt $(SDOUT)/kaihen/licenses/
	rm -rf $(BASE_DIR)

# LayeredFS is built by HEN's Makefile (its resident images), so it is not one
# of the components, but it is cleaned with them.
clean:
	for component in $(COMPONENTS); do $(MAKE) -C $$component clean; done
	$(MAKE) -C layeredfs clean LIBOUNCE_NX=$(abspath $(LIBOUNCE))
	rm -rf $(SDOUT) build/release

.PHONY: all clean sdout $(COMPONENTS)
