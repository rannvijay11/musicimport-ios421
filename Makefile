# Build MusicImport for armv6 / iOS 4.2.1 without an iOS SDK.
#
# Cross-compiles with clang using the minimal self-written headers in include/
# and links Mach-O armv6 binaries with a cctools-port ld64.

SHELL       := /bin/sh
TARGET      := armv6-apple-ios4.2.1
CLANG       ?= clang
TMP_ROOT    ?= $(HOME)/usr/tmp/opencode
DEFAULT_LD  := $(TMP_ROOT)/cctools-port/cctools/ld64/src/ld/ld
LD64        ?= $(DEFAULT_LD)
PYTHON      ?= python3
DPKG_DEB    ?= dpkg-deb

BUILD       := build
STUBS       := $(BUILD)/stubs
PKG_TMP     ?= $(TMP_ROOT)/mi-pkgroot
PKG_ROOT    := $(PKG_TMP)/root
PKG_NAME    := com.musicimport.ifile
VERSION     := 0.1.0
DEB         := $(BUILD)/musicimport_$(VERSION)_iphoneos-arm.deb

INCLUDES    := -nostdinc -isystem include
CFLAGS      := -target $(TARGET) $(INCLUDES) -fno-objc-arc -fblocks \
               -fno-stack-protector -Wall -Wextra -O2
# Host parser test uses the host clang and the same portable headers.
HOST_CFLAGS := -nostdinc -isystem include -Wall -Wextra -O2
LD_BASE     := -arch armv6 -platform_version ios 4.2.1 4.2.1
TEST_RUN_DIR ?= $(TMP_ROOT)/run

CLI_OBJS    := $(BUILD)/main.o $(BUILD)/importer.o $(BUILD)/metadata.o
DYLIB_OBJS  := $(BUILD)/tweak.o $(BUILD)/importer.o $(BUILD)/metadata.o

.PHONY: all cli dylib stubs test package clean sign verify

all: cli dylib sign verify

cli: $(BUILD)/musicimport
dylib: $(BUILD)/musicimport.dylib

$(BUILD):
	mkdir -p $(BUILD)

$(STUBS):
	mkdir -p $(STUBS)/Foundation.framework $(STUBS)/UIKit.framework

$(BUILD)/stub.c: | $(BUILD)
	printf 'int mi_stub_anchor = 0;\n' > $@

$(BUILD)/stub.o: $(BUILD)/stub.c
	$(CLANG) -target $(TARGET) $(INCLUDES) -c $< -o $@

$(STUBS)/Foundation.framework/Foundation: $(BUILD)/stub.o | $(STUBS)
	$(LD64) -arch armv6 -dylib \
		-install_name /System/Library/Frameworks/Foundation.framework/Foundation \
		-platform_version ios 4.2.1 4.2.1 -o $@ $<

$(STUBS)/UIKit.framework/UIKit: $(BUILD)/stub.o | $(STUBS)
	$(LD64) -arch armv6 -dylib \
		-install_name /System/Library/Frameworks/UIKit.framework/UIKit \
		-platform_version ios 4.2.1 4.2.1 -o $@ $<

$(STUBS)/libsubstrate.dylib: $(BUILD)/stub.o | $(STUBS)
	$(LD64) -arch armv6 -dylib -install_name /usr/lib/libsubstrate.dylib \
		-platform_version ios 4.2.1 4.2.1 -o $@ $<

stubs: $(STUBS)/Foundation.framework/Foundation \
       $(STUBS)/UIKit.framework/UIKit \
       $(STUBS)/libsubstrate.dylib

$(BUILD)/metadata.o: src/metadata.c src/metadata.h | $(BUILD)
	$(CLANG) $(CFLAGS) -c $< -o $@

$(BUILD)/importer.o: src/importer.m src/importer.h src/metadata.h include/Foundation/Foundation.h include/UIKit/UIKit.h | $(BUILD)
	$(CLANG) $(CFLAGS) -c $< -o $@

$(BUILD)/main.o: src/main.m src/importer.h src/metadata.h include/Foundation/Foundation.h | $(BUILD)
	$(CLANG) $(CFLAGS) -c $< -o $@

$(BUILD)/tweak.o: src/tweak.m src/importer.h include/Foundation/Foundation.h include/UIKit/UIKit.h | $(BUILD)
	$(CLANG) $(CFLAGS) -c $< -o $@

$(BUILD)/musicimport: $(CLI_OBJS) stubs
	$(LD64) $(LD_BASE) -execute -no_encryption -F $(STUBS) -framework Foundation \
		-undefined dynamic_lookup -adhoc_codesign -o $@ $(CLI_OBJS)

$(BUILD)/musicimport.dylib: $(DYLIB_OBJS) stubs
	$(LD64) $(LD_BASE) -dylib \
		-install_name /Library/MobileSubstrate/DynamicLibraries/musicimport.dylib \
		-F $(STUBS) -framework Foundation -framework UIKit \
		-L $(STUBS) -lsubstrate \
		-undefined dynamic_lookup -adhoc_codesign -o $@ $(DYLIB_OBJS)

sign: $(BUILD)/musicimport $(BUILD)/musicimport.dylib
	$(PYTHON) scripts/adhoc_sign.py $(BUILD)/musicimport $(BUILD)/musicimport.dylib

verify: cli dylib sign
	$(PYTHON) scripts/verify_macho.py $(BUILD)/musicimport $(BUILD)/musicimport.dylib

test: $(BUILD)/test_parser
	mkdir -p $(TEST_RUN_DIR)
	cp $(BUILD)/test_parser $(TEST_RUN_DIR)/test_parser
	chmod +x $(TEST_RUN_DIR)/test_parser
	$(TEST_RUN_DIR)/test_parser

$(BUILD)/test_parser: tests/test_parser.c src/metadata.c src/metadata.h | $(BUILD)
	$(CLANG) $(HOST_CFLAGS) tests/test_parser.c src/metadata.c -o $@

package: all
	rm -rf $(PKG_ROOT) $(DEB)
	mkdir -p $(PKG_ROOT)/DEBIAN \
		$(PKG_ROOT)/usr/bin \
		$(PKG_ROOT)/Library/MobileSubstrate/DynamicLibraries
	install -m 0755 $(BUILD)/musicimport $(PKG_ROOT)/usr/bin/musicimport
	install -m 0755 $(BUILD)/musicimport.dylib \
		$(PKG_ROOT)/Library/MobileSubstrate/DynamicLibraries/musicimport.dylib
	install -m 0644 packaging/Library/MobileSubstrate/DynamicLibraries/musicimport.plist \
		$(PKG_ROOT)/Library/MobileSubstrate/DynamicLibraries/musicimport.plist
	install -m 0644 packaging/DEBIAN/control $(PKG_ROOT)/DEBIAN/control
	install -m 0755 packaging/DEBIAN/postinst $(PKG_ROOT)/DEBIAN/postinst
	find $(PKG_ROOT) -type d -exec chmod 0755 {} +
	(cd $(PKG_ROOT) && find . -type f ! -path './DEBIAN/*' | sed 's|^\./||' | xargs md5sum > DEBIAN/md5sums)
	$(DPKG_DEB) --build -Zgzip --root-owner-group $(PKG_ROOT) $(DEB)
	@echo "Built $(DEB)"

clean:
	rm -rf $(BUILD)
