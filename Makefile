CXX      ?= g++
PKGS     := gtk4
CXXFLAGS ?= -O2 -pipe
CXXFLAGS += -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
CXXFLAGS += $(shell pkg-config --cflags $(PKGS))
LDLIBS   += $(shell pkg-config --libs $(PKGS))

APP_ID := local.editor.Editor
BIN    := editor
PREFIX ?= $(HOME)/.local

CORE := $(wildcard src/core/*.cpp)
APP  := $(wildcard src/app/*.cpp)
OBJ  := $(patsubst src/%.cpp,build/%.o,$(CORE) $(APP))

all: $(BIN)

$(BIN): $(OBJ)
	$(CXX) $(LDFLAGS) -o $@ $^ $(LDLIBS)

# Core modules only see their own directory: they can't include each other or the app.
build/core/%.o: src/core/%.cpp src/core/%.hpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Isrc/core -c -o $@ $<

build/app/%.o: src/app/%.cpp $(wildcard src/app/*.hpp src/core/*.hpp)
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -Isrc -c -o $@ $<

# Proves each core module stands alone: its header compiles by itself, and it
# includes no other project file.
check:
	@for h in src/core/*.hpp; do \
	  echo "#include \"$$h\"" | $(CXX) $(CXXFLAGS) -x c++ -fsyntax-only - || exit 1; done
	@for f in src/core/*.cpp src/core/*.hpp; do \
	  own=$$(basename $${f%.*}).hpp; \
	  grep -o '#include "[^"]*"' $$f | grep -v "\"$$own\"" && { echo "$$f depends on another module"; exit 1; }; \
	done; echo "core modules are standalone"

install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(PREFIX)/bin/$(BIN)
	@mkdir -p build
	sed 's|^Exec=.*|Exec=$(PREFIX)/bin/$(BIN) %F|' data/$(APP_ID).desktop > build/$(APP_ID).desktop
	install -Dm644 build/$(APP_ID).desktop $(DESTDIR)$(PREFIX)/share/applications/$(APP_ID).desktop
	install -Dm644 data/icons/$(APP_ID).svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(APP_ID).svg
	for s in 16 32 48 64 128 256; do \
	  install -Dm644 data/icons/$(APP_ID)-$$s.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/$(APP_ID).png; done
	-gtk4-update-icon-cache -qtf $(DESTDIR)$(PREFIX)/share/icons/hicolor 2>/dev/null
	-update-desktop-database -q $(DESTDIR)$(PREFIX)/share/applications 2>/dev/null

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(BIN) $(DESTDIR)$(PREFIX)/share/applications/$(APP_ID).desktop
	rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/$(APP_ID).svg
	for s in 16 32 48 64 128 256; do rm -f $(DESTDIR)$(PREFIX)/share/icons/hicolor/$${s}x$${s}/apps/$(APP_ID).png; done

clean:
	rm -rf build $(BIN)

.PHONY: all check install uninstall clean
