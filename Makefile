# XClock Tiny — build, install, uninstall, and release packaging.
APP        := xclock_tiny
VERSION    := $(shell xargs < VERSION 2>/dev/null || echo v0.10.0)
CC         ?= gcc
PKG_CONFIG ?= pkg-config
PKGS       := x11 xft xext xrender fontconfig
CFLAGS     ?= -Wall -Wextra -O2
CPPFLAGS   := -Isrc -DXCLOCK_TINY_VERSION=\"$(VERSION)\" $(shell $(PKG_CONFIG) --cflags $(PKGS))
LDLIBS     := $(shell $(PKG_CONFIG) --libs $(PKGS)) -lm

SRCS       := $(wildcard src/*.c)
HDRS       := $(wildcard src/*.h)

.DEFAULT_GOAL := build

.PHONY: all build run install update rebuild uninstall package release clean

all: build

build: $(APP)

$(APP): $(SRCS) $(HDRS) VERSION
	$(CC) $(CFLAGS) $(CPPFLAGS) $(SRCS) -o $(APP) $(LDLIBS)

run: build
	./$(APP)

install:
	./install.sh install

update:
	./install.sh update

rebuild:
	./install.sh rebuild

uninstall:
	./install.sh uninstall

package:
	./package-release.sh $(VERSION)

release: package

clean:
	rm -f $(APP)
	rm -rf dist
