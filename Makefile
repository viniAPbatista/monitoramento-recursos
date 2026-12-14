CC      ?= gcc
CFLAGS  ?= -O2 -pipe -Wall -Wextra
PKGS     = gtk+-3.0
PREFIX  ?= $(HOME)/.local

monitor-recursos: monitor.c
	$(CC) $(CFLAGS) $(shell pkg-config --cflags $(PKGS)) -o $@ $< $(shell pkg-config --libs $(PKGS)) -lm -s

install: monitor-recursos
	install -Dm755 monitor-recursos $(PREFIX)/bin/monitor-recursos
	install -Dm644 monitor-recursos.svg $(PREFIX)/share/icons/hicolor/scalable/apps/monitor-recursos.svg
	install -Dm644 monitor-recursos.desktop $(PREFIX)/share/applications/monitor-recursos.desktop
	sed -i 's|^Exec=.*|Exec=$(PREFIX)/bin/monitor-recursos|' $(PREFIX)/share/applications/monitor-recursos.desktop

uninstall:
	rm -f $(PREFIX)/bin/monitor-recursos $(PREFIX)/share/applications/monitor-recursos.desktop \
	      $(PREFIX)/share/icons/hicolor/scalable/apps/monitor-recursos.svg

clean:
	rm -f monitor-recursos

.PHONY: install uninstall clean
