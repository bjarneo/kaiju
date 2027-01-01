# Kaiju needs these packages: wayland libxkbcommon mesa freetype2 harfbuzz fontconfig libpng libjpeg-turbo libwebp.
BLOOD ?= $(or $(wildcard .toolchain/blood),blood)
PREFIX ?= $(HOME)/.local
SOURCES := package.blood $(wildcard src/*.blood native/*.c native/*.h native/protocol/*)
ID := org.omarchy.kaiju

.PHONY: all test check install uninstall clean

all: build/kaiju

build/kaiju: $(SOURCES)
	@mkdir -p build
	$(BLOOD) build kaiju.main --opt 3 --lto thin -o $@

test:
	$(BLOOD) test --release

check: build/kaiju
	sh tests/window.sh build/kaiju

install: build/kaiju
	install -Dm755 build/kaiju $(DESTDIR)$(PREFIX)/bin/kaiju
	ln -sf kaiju $(DESTDIR)$(PREFIX)/bin/kaijuclient
	install -Dm644 assets/$(ID).desktop $(DESTDIR)$(PREFIX)/share/applications/$(ID).desktop
	install -Dm644 assets/$(ID).svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(ID).svg
	@if command -v tic >/dev/null 2>&1; then mkdir -p $(DESTDIR)$(PREFIX)/share/terminfo && tic -x -o $(DESTDIR)$(PREFIX)/share/terminfo assets/kaiju.terminfo; fi

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/kaiju $(DESTDIR)$(PREFIX)/bin/kaijuclient
	rm -f $(DESTDIR)$(PREFIX)/share/applications/$(ID).desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(ID).svg
	@[ -n "$(DESTDIR)" ] || grep -ls "Kaiju writes this file" "$(HOME)/.config/omarchy/icons"/*/$(ID).svg.tpl 2>/dev/null | xargs -r rm -f
	rm -f $(DESTDIR)$(PREFIX)/share/terminfo/k/kaiju $(DESTDIR)$(PREFIX)/share/terminfo/k/kaiju-direct

clean:
	rm -rf build
