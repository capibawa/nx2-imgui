# make             all examples. each folder in examples/homebrew and examples/overlay is one
# make homebrew    only the homebrew apps. RELEASE=1 leaves out drako3d's debug checks
# make overlay     only the kaihen plugins: the host, nx2-imgui.nso, and the examples that need it
# make check       tests, run on the pc
# make shaders     rebuild the embedded shaders

ifeq ($(strip $(DEVKITPRO)),)
$(error "DEVKITPRO is not set")
endif
ifeq ($(strip $(IMGUI_DIR)),)
$(error "IMGUI_DIR is not set, point it to dear imgui 1.93.1 or later")
endif

include $(DEVKITPRO)/libounce/switch2_rules

APP_TITLE   := Dear ImGui Demo
APP_AUTHOR  := capibawa
APP_VERSION := 0.4.0

ifeq ($(strip $(RELEASE)),)
DEBUG       := -debug
DRAKO3D     := -ldrako3dd
else
DRAKO3D     := -ldrako3d
NDEBUG      := -DNDEBUG
endif

CPPFLAGS    += -I$(IMGUI_DIR) -I$(LIBNX)/include
ARCH        := $(SWITCH2_CPU) -mtp=soft -fPIE
CXXFLAGS    += -g -O2 -Wall -ffunction-sections -fdata-sections -fno-rtti -fno-exceptions $(ARCH)
LDFLAGS     := -specs=$(LIBNX)/switch.specs -g $(ARCH) -Wl,--gc-sections -L$(PORTLIBS_SWITCH2)/lib -L$(LIBNX)/lib
HOSTCXX     ?= g++
HOSTFLAGS   := -g -O1 -Wall -fsanitize=address,undefined

HOMEBREW    := $(patsubst examples/homebrew/%/main.cpp,%,$(wildcard examples/homebrew/*/main.cpp))
OVERLAYS    := $(patsubst examples/overlay/%/main.cpp,%,$(wildcard examples/overlay/*/main.cpp))
# parts of overlay/ that the host uses too
SHARED      := overlay/log.cpp overlay/picture.cpp overlay/ui.cpp
IMGUI       := imgui.cpp imgui_demo.cpp imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp
vpath imgui%.cpp $(IMGUI_DIR)
objects      = $(patsubst %.cpp,build/$(1)/%.o,$(2))

.PHONY: all homebrew overlay check shaders clean
.SECONDARY:
.SECONDEXPANSION:

all: homebrew overlay
homebrew: $(HOMEBREW:%=nx2-imgui-%$(DEBUG).nro)
overlay: nx2-imgui.nso $(OVERLAYS:%=nx2-imgui-%.nso)

# ---- homebrew

# imgui opens links with fork and execvp, which don't exist here. overlay/imgui_config.h has it for plugins
NO_SHELL    := -DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS

nx2-imgui-%$(DEBUG).nro: build/homebrew$(DEBUG)/%.elf build/homebrew.nacp
	elf2nro $< $@ --icon=$(LIBNX)/default_icon.jpg --nacp=build/homebrew.nacp

build/homebrew.nacp: Makefile
	@mkdir -p $(@D)
	nacptool --create "$(APP_TITLE)" "$(APP_AUTHOR)" "$(APP_VERSION)" $@

$(HOMEBREW:%=build/homebrew$(DEBUG)/%.elf): build/homebrew$(DEBUG)/%.elf: $$(call objects,homebrew$(DEBUG),$$(wildcard examples/homebrew/$$*/*.cpp backends/*.cpp) $(IMGUI))
	$(CXX) $(LDFLAGS) $^ $(DRAKO3D) -lnx -o $@

build/homebrew$(DEBUG)/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) $(NO_SHELL) $(NDEBUG) -Ibackends $(CXXFLAGS) -std=gnu++17 -c $< -o $@

# ---- overlays

USER_CONFIG  = -DIMGUI_USER_CONFIG='"imgui_config.h"'

nx2-imgui.nso: build/overlay/host.elf
	elf2nso $< $@

nx2-imgui-%.nso: build/overlay/%.elf
	elf2nso $< $@

# ounce_core is libounce without mimalloc, which doesn't fit a plugin's heap
LINK_PLUGIN  = $(CXX) $(LDFLAGS) $^ -lkaihen_plugin -lounce_core -o $@

build/overlay/host.elf: $(call objects,overlay,$(wildcard host/*.cpp) $(SHARED) $(IMGUI))
	$(LINK_PLUGIN)

$(OVERLAYS:%=build/overlay/%.elf): build/overlay/%.elf: $$(call objects,overlay,$$(wildcard examples/overlay/$$*/*.cpp overlay/*.cpp) $(IMGUI))
	$(LINK_PLUGIN)

build/overlay/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) $(USER_CONFIG) -Ioverlay $(CXXFLAGS) -std=gnu++20 -c $< -o $@

# the cheat plugin contains this, and puts it into games. the id is how it finds it again
HELPER      := examples/overlay/cheats/helper
HELPER_ID   := 0x6e78322d696d6775692d636865617473
HELPER_ARCH := $(SWITCH2_CPU) -mtp=soft -fPIC -ffixed-x18

build/overlay/cheats_helper.nso: build/overlay/cheats_helper.elf
	elf2nso $< $@

build/overlay/cheats_helper.elf: $(wildcard $(HELPER)/*) examples/overlay/cheats/cheat_link.h Makefile
	@mkdir -p $(@D)
	$(CXX) $(HELPER_ARCH) -I$(LIBNX)/include -std=gnu++20 -O3 -Wall -fvisibility=hidden -fno-rtti -fno-exceptions -fno-asynchronous-unwind-tables \
		-nostdlib -shared -Wl,-T,$(HELPER)/helper.ld -Wl,-init=HelperInit -Wl,-Bsymbolic -Wl,--gc-sections -Wl,-z,text -Wl,--hash-style=sysv \
		-Wl,--exclude-libs=ALL -Wl,--build-id=$(HELPER_ID) $(filter %.s %.cpp,$^) -L$(LIBNX)/lib -lounce_core -lc -lgcc -o $@

build/overlay/examples/overlay/cheats/helper_file.o: CPPFLAGS += --embed-dir=build/overlay -DAPP_VERSION='"$(APP_VERSION)"'
build/overlay/examples/overlay/cheats/helper_file.o: build/overlay/cheats_helper.nso

# for vector instructions
build/overlay/host/raster.o: CXXFLAGS += -O3

# ---- tests

TESTS       := $(patsubst %.cpp,build/check/%,$(wildcard tests/*/*_test.cpp))

# what each one tests. host_test includes main.cpp
PICTURE     := host/plugin_picture.cpp host/raster.cpp overlay/picture.cpp $(IMGUI)
build/check/tests/backends/ounce_test:    $(call objects,check,backends/imgui_impl_ounce.cpp $(IMGUI))
build/check/tests/cheats/cheats_test:     $(call objects,check,examples/overlay/cheats/cheats.cpp examples/overlay/cheats/helper/search.cpp)
build/check/tests/cheats/install_test:    $(call objects,check,examples/overlay/cheats/install.cpp overlay/log.cpp)
build/check/tests/cheats/menu_test:       $(call objects,check,examples/overlay/cheats/cheats.cpp examples/overlay/cheats/helper/search.cpp overlay/ui.cpp $(IMGUI))
build/check/tests/fps/game_stats_test:    $(call objects,check,examples/overlay/fps/game_stats.cpp overlay/game.cpp)
build/check/tests/fps/hud_test:           $(call objects,check,examples/overlay/fps/frame_times.cpp examples/overlay/fps/hud.cpp overlay/ui.cpp $(IMGUI))
build/check/tests/fps/menu_test:          $(call objects,check,examples/overlay/fps/frame_times.cpp examples/overlay/fps/hud.cpp examples/overlay/fps/settings.cpp overlay/ui.cpp $(IMGUI))
build/check/tests/fps/sampler_test:       $(call objects,check,examples/overlay/fps/frame_times.cpp examples/overlay/fps/sampler.cpp)
build/check/tests/fps/settings_test:      $(call objects,check,examples/overlay/fps/settings.cpp)
build/check/tests/fps/system_stats_test:  $(call objects,check,examples/overlay/fps/system_stats.cpp)
build/check/tests/host/host_test:         $(call objects,check,host/plugins.cpp overlay/ui.cpp $(PICTURE))
build/check/tests/host/picture_test:      $(call objects,check,$(PICTURE))
build/check/tests/host/raster_test:       $(call objects,check,$(PICTURE))
build/check/tests/host/screen_test:       $(call objects,check,host/screen.cpp)
build/check/tests/host/system_test:       $(call objects,check,host/system.cpp)
build/check/tests/session/session_test:   $(call objects,check,host/session.cpp)
build/check/tests/mods/menu_test:         $(call objects,check,examples/overlay/mods/files.cpp examples/overlay/mods/mods.cpp overlay/log.cpp overlay/ui.cpp $(IMGUI))
build/check/tests/mods/mods_test:         $(call objects,check,examples/overlay/cheats/install.cpp)
build/check/tests/mods/patches_test:      $(call objects,check,examples/overlay/mods/patches.cpp overlay/game.cpp)
build/check/tests/mods/names_test:        $(call objects,check,examples/overlay/mods/names.cpp examples/overlay/mods/inflate.cpp)
build/check/tests/plugins/menu_test:      $(call objects,check,examples/overlay/plugins/manager.cpp overlay/log.cpp overlay/ui.cpp $(IMGUI))
build/check/tests/overlay/overlay_test:   $(call objects,check,overlay/overlay.cpp overlay/ui.cpp $(PICTURE))
build/check/tests/overlay/settings_test:  $(call objects,check,overlay/log.cpp overlay/settings.cpp)

check: $(TESTS)
	@set -e; for test in $^; do echo "$$test"; $$test; done

$(TESTS): %: %.o
	$(HOSTCXX) $(HOSTFLAGS) $^ -o $@

# the backends have a fake console of their own, and the session test uses the real libounce headers
FAKES        = -std=gnu++20 $(USER_CONFIG) -Itests/console -Ihost -Ioverlay -Iexamples/overlay/fps -Iexamples/overlay/cheats
build/check/backends/%.o build/check/tests/backends/%.o: FAKES = -std=gnu++17 -Itests/backends -Ibackends
build/check/host/session.o build/check/tests/session/%.o: FAKES = -std=gnu++20 -Itests/session -Ihost -I$(LIBNX)/include

build/check/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(HOSTCXX) -MMD -MP $(FAKES) -I$(IMGUI_DIR) $(HOSTFLAGS) -c $< -o $@

# ---- shaders. needs uam2, those built with uam (switch 1) load without an error but don't work

shaders: build/imgui_vsh.dksh build/imgui_fsh.dksh
	{ echo '// generated by "make shaders", do not edit'; echo '#pragma once'; \
	for shader in $^; do \
		echo "static const unsigned char $$(basename $$shader .dksh)_dksh[] = {"; \
		od -An -v -tu1 -w24 $$shader | sed 's/  */,/g;s/^,//;s/$$/,/'; \
		echo '};'; \
	done; } > build/shaders.h
	mv build/shaders.h backends/imgui_impl_drako3d_shaders.h

build/%_vsh.dksh: shaders/%_vsh.glsl
	@mkdir -p $(@D)
	uam2 -s vert -o $@ $<

build/%_fsh.dksh: shaders/%_fsh.glsl
	@mkdir -p $(@D)
	uam2 -s frag -o $@ $<

clean:
	rm -rf build nx2-imgui*.nro nx2-imgui*.nso

-include $(shell find build -name '*.d' 2>/dev/null)
