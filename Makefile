# Kaiju needs these packages: wayland libxkbcommon mesa freetype2 harfbuzz fontconfig libpng libjpeg-turbo libwebp.
BLOOD ?= $(or $(wildcard .toolchain/blood),blood)
PREFIX ?= $(HOME)/.local
SOURCES := package.blood $(wildcard src/*.blood native/*.c native/*.h native/protocol/*)
ID := org.omarchy.kaiju

.PHONY: all test install uninstall clean

all: build/kaiju

build/kaiju: $(SOURCES)
	@mkdir -p build
	$(BLOOD) build kaiju.main --opt 3 -o $@

test:
	$(BLOOD) test --release

install: build/kaiju
	install -Dm755 build/kaiju $(DESTDIR)$(PREFIX)/bin/kaiju
	install -Dm644 assets/$(ID).desktop $(DESTDIR)$(PREFIX)/share/applications/$(ID).desktop
	install -Dm644 assets/$(ID).svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(ID).svg

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/kaiju
	rm -f $(DESTDIR)$(PREFIX)/share/applications/$(ID).desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(ID).svg

clean:
	rm -rf build
