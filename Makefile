# make             everything, into dist/. each folder in examples/app with a main.cpp is an app, each in examples/plugin and plugins
#                  a plugin, and each in examples/mod a mod for games. the demo plugin is built as a mod too
# make apps        only the apps. RELEASE=1 leaves out drako3d's debug checks
# make overlay     only the kaihen plugins: the overlay, nx2-imgui.nso, and the plugins that need it
# make mods        only the mods for games
# make check       tests, run on the pc
# make shaders     rebuild the embedded shaders

ifeq ($(strip $(DEVKITPRO)),)
$(error "DEVKITPRO is not set")
endif
ifeq ($(strip $(IMGUI_DIR)),)
$(error "IMGUI_DIR is not set, point it to dear imgui 1.93.1 or later")
endif

include $(DEVKITPRO)/libounce/switch2_rules

APP_AUTHOR  := capibawa
APP_VERSION := 0.12.0

ifeq ($(strip $(RELEASE)),)
DEBUG       := -debug
DRAKO3D     := -ldrako3dd
else
DRAKO3D     := -ldrako3d
NDEBUG      := -DNDEBUG
endif

CPPFLAGS    += -I$(IMGUI_DIR) -I$(LIBNX)/include -DAPP_VERSION='"$(APP_VERSION)"'
ARCH        := $(SWITCH2_CPU) -mtp=soft -fPIE
CXXFLAGS    += -g -O2 -Wall -ffunction-sections -fdata-sections -fno-rtti -fno-exceptions $(ARCH)
LDFLAGS     := -specs=$(LIBNX)/switch.specs -g $(ARCH) -Wl,--gc-sections -L$(PORTLIBS_SWITCH2)/lib -L$(LIBNX)/lib
HOSTCXX     ?= g++
HOSTFLAGS   := -g -O1 -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined

APPS        := $(patsubst examples/app/%/main.cpp,%,$(wildcard examples/app/*/main.cpp))
PLUGIN_EXAMPLES := $(patsubst examples/plugin/%/main.cpp,%,$(wildcard examples/plugin/*/main.cpp))
PLUGINS     := $(PLUGIN_EXAMPLES) $(patsubst plugins/%/main.cpp,%,$(wildcard plugins/*/main.cpp))
MODS        := demo $(patsubst examples/mod/%/main.cpp,%,$(wildcard examples/mod/*/main.cpp))
# what more than one of the overlay, plugins and mods use
COMMON      := $(wildcard src/common/*.cpp)
IMGUI       := imgui.cpp imgui_draw.cpp imgui_tables.cpp imgui_widgets.cpp
EXAMPLE_UI  := $(IMGUI) imgui_demo.cpp
vpath imgui%.cpp $(IMGUI_DIR)
objects      = $(patsubst %.cpp,build/$(1)/%.o,$(2))

# or the output of tests that run at the same time is mixed
MAKEFLAGS   += --output-sync

.PHONY: all apps overlay mods check shaders clean
.SECONDARY:
.SECONDEXPANSION:

all: apps overlay mods
apps: $(APPS:%=dist/nx2-imgui-%$(DEBUG).nro)
overlay: dist/nx2-imgui.nso $(PLUGINS:%=dist/nx2-imgui-%.nso)
mods: $(MODS:%=dist/mod-%.nso)

# ---- apps

# for Overlay_Notify
NOTIFY      := src/app/link.cpp src/common/link.cpp src/common/notify.cpp

# imgui opens links with fork and execvp, which don't exist here. include/nx2-imgui/imgui_config.h has it for plugins and mods
NO_SHELL    := -DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS

# the files in an app's romfs folder are at romfs:/
romfs_files  = $(if $(wildcard examples/app/$*/romfs),$(shell find examples/app/$*/romfs))
dist/nx2-imgui-%$(DEBUG).nro: build/app$(DEBUG)/%.elf build/app/%.nacp $$(romfs_files)
	@mkdir -p $(@D)
	elf2nro $< $@ --icon=$(LIBNX)/default_icon.jpg --nacp=build/app/$*.nacp $(addprefix --romfsdir=,$(wildcard examples/app/$*/romfs))

# "Dear ImGui File Picker" for examples/app/file-picker
build/app/%.nacp: Makefile
	@mkdir -p $(@D)
	nacptool --create "Dear ImGui $$(echo $* | sed 's/-/ /g; s/\<./\u&/g')" "$(APP_AUTHOR)" "$(APP_VERSION)" $@

$(APPS:%=build/app$(DEBUG)/%.elf): build/app$(DEBUG)/%.elf: $$(call objects,app$(DEBUG),$$(wildcard examples/app/$$*/*.cpp) backends/imgui_impl_drako3d.cpp backends/imgui_impl_ounce.cpp $(NOTIFY) $(EXAMPLE_UI))
	$(CXX) $(LDFLAGS) $^ $(DRAKO3D) -lnx -o $@

# the dockerfile has the versions of the toolchain
build/app$(DEBUG)/%.o: %.cpp Makefile Dockerfile
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) $(NO_SHELL) $(NDEBUG) -Iinclude -Ibackends $(CXXFLAGS) -std=gnu++17 -c $< -o $@

# for stb_image.h
$(patsubst %,build/app$(DEBUG)/examples/app/%/main.o,image download): CPPFLAGS += -I$(or $(STB_DIR),$(error STB_DIR is not set, build the docker image again))

# ---- mods for games

MODULE       := src/startup/start.s src/startup/module.ld Makefile Dockerfile
# games may use x18
MODULE_FLAGS := $(SWITCH2_CPU) -mtp=soft -fPIC -ffixed-x18 -Wall -fvisibility=hidden -fno-rtti -fno-exceptions -fno-asynchronous-unwind-tables -fno-threadsafe-statics
MODULE_LINK  := -nostdlib -shared -Wl,-T,src/startup/module.ld -Wl,-Bsymbolic -Wl,--gc-sections -Wl,-z,text -Wl,--hash-style=sysv -Wl,--exclude-libs=ALL -Wl,-z,defs

$(MODS:%=dist/mod-%.nso): dist/mod-%.nso: build/mod/%.elf
	@mkdir -p $(@D)
	elf2nso $< $@

$(MODS:%=build/mod/%.elf): build/mod/%.elf: $$(call objects,mod,$$(wildcard examples/plugin/$$*/*.cpp examples/mod/$$*/*.cpp src/mod/*.cpp src/startup/*.cpp) backends/imgui_impl_nvn.cpp $(COMMON) $(EXAMPLE_UI)) $(MODULE)
	$(CXX) $(MODULE_FLAGS) $(MODULE_LINK) -Wl,-init=ModuleInit -Wl,--build-id $(filter %.o %.s,$^) -L$(LIBNX)/lib -lounce_core -lc -lm -lgcc -o $@

build/mod/%.o: %.cpp Makefile Dockerfile
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) -DIMGUI_USER_CONFIG='"nx2-imgui/mod_config.h"' -Iinclude -g -O2 -ffunction-sections -fdata-sections $(MODULE_FLAGS) -std=gnu++20 -c $< -o $@

# ---- the overlay and its plugins

USER_CONFIG  = -DIMGUI_USER_CONFIG='"nx2-imgui/imgui_config.h"'

dist/nx2-imgui.nso: build/overlay/overlay.elf
	@mkdir -p $(@D)
	elf2nso $< $@

dist/nx2-imgui-%.nso: build/overlay/%.elf
	@mkdir -p $(@D)
	elf2nso $< $@

# ounce_core is libounce without mimalloc, which doesn't fit a plugin's heap
LINK_PLUGIN  = $(CXX) $(LDFLAGS) $^ -lkaihen_plugin -lounce_core -o $@

# the updater gets its files like the download example
HTTP         := examples/app/download/http.cpp

build/overlay/overlay.elf: $(call objects,overlay,$(wildcard src/overlay/*.cpp) $(patsubst %,src/plugin/%.cpp,control heap link log session settings system_fonts) $(COMMON) $(HTTP) $(IMGUI))
	$(LINK_PLUGIN)

build/overlay/src/overlay/%.o: CPPFLAGS += -Isrc/common -Iexamples/app/common -Iexamples/app/download

$(PLUGINS:%=build/overlay/%.elf): build/overlay/%.elf: $$(call objects,overlay,$$(wildcard examples/plugin/$$*/*.cpp plugins/$$*/*.cpp src/plugin/*.cpp) $(COMMON) $(IMGUI))
	$(LINK_PLUGIN)

$(PLUGIN_EXAMPLES:%=build/overlay/%.elf): build/overlay/imgui_demo.o

# for stb_image.h
build/overlay/examples/plugin/image/main.o: CPPFLAGS += -I$(or $(STB_DIR),$(error STB_DIR is not set, build the docker image again))

build/overlay/%.o: %.cpp Makefile Dockerfile
	@mkdir -p $(@D)
	$(CXX) -MMD -MP $(CPPFLAGS) $(USER_CONFIG) -Iinclude $(CXXFLAGS) -std=gnu++20 -c $< -o $@

# ours also use what isn't for others
build/overlay/plugins/%.o: CPPFLAGS += -Isrc/common -Isrc/plugin

# the cheat plugin contains this, and puts it into games. the id is how it finds it again
HELPER      := plugins/cheats/helper
HELPER_ID   := 0x6e78322d696d6775692d636865617473

build/overlay/cheats_helper.nso: build/overlay/cheats_helper.elf
	elf2nso $< $@

build/overlay/cheats_helper.elf: $(wildcard $(HELPER)/*) plugins/cheats/cheat_link.h plugins/cheats/code_format.h src/common/thread.h $(MODULE)
	@mkdir -p $(@D)
	$(CXX) $(MODULE_FLAGS) $(MODULE_LINK) -I$(PORTLIBS_SWITCH2)/include -I$(LIBNX)/include -std=gnu++20 -O3 -Wl,-init=HelperInit -Wl,--build-id=$(HELPER_ID) \
		$(filter %.s %.cpp,$^) -L$(LIBNX)/lib -lounce_core -lc -lgcc -o $@

build/overlay/plugins/cheats/helper_file.o: CPPFLAGS += --embed-dir=build/overlay
build/overlay/plugins/cheats/helper_file.o: build/overlay/cheats_helper.nso

# the fps plugin contains this, and has kaihen add it to games. it's called instead of functions that it doesn't know all of,
# so it leaves the vector registers alone
build/overlay/frame_counter.nso: build/overlay/frame_counter.elf
	elf2nso $< $@

build/overlay/frame_counter.elf: plugins/fps/counter/main.cpp src/mod/links.cpp plugins/fps/frame_counter.h src/common/module_data.h src/common/present_link.h include/nx2-imgui/links.h $(MODULE)
	@mkdir -p $(@D)
	$(CXX) $(MODULE_FLAGS) -mgeneral-regs-only $(MODULE_LINK) -Iinclude -I$(LIBNX)/include -std=gnu++20 -O2 -Wl,-init=CounterInit -Wl,--build-id \
		$(filter %.s %.cpp,$^) -L$(LIBNX)/lib -lounce_core -lc -lgcc -o $@

build/overlay/plugins/fps/counter_file.o: CPPFLAGS += --embed-dir=build/overlay
build/overlay/plugins/fps/counter_file.o: build/overlay/frame_counter.nso

# the game tuner plugin contains this, and has kaihen add it to the games that the user wants. like the counter, it passes on
# arguments that it doesn't know
build/overlay/game_tuner.nso: build/overlay/game_tuner.elf
	elf2nso $< $@

build/overlay/game_tuner.elf: plugins/game-tuner/module/main.cpp src/mod/links.cpp plugins/game-tuner/speed_link.h plugins/fps/frame_counter.h src/common/module_data.h src/common/present_link.h include/nx2-imgui/links.h $(MODULE)
	@mkdir -p $(@D)
	$(CXX) $(MODULE_FLAGS) -mgeneral-regs-only $(MODULE_LINK) -Iinclude -I$(LIBNX)/include -std=gnu++20 -O2 -Wl,-init=SpeedInit -Wl,--build-id \
		$(filter %.s %.cpp,$^) -L$(LIBNX)/lib -lounce_core -lc -lgcc -o $@

build/overlay/plugins/game-tuner/module_file.o: CPPFLAGS += --embed-dir=build/overlay
build/overlay/plugins/game-tuner/module_file.o: build/overlay/game_tuner.nso

# smaller, all plugins share little memory
build/overlay/plugins/%/main.o build/overlay/plugins/%/settings.o: CXXFLAGS += -Os
$(patsubst %,build/overlay/src/overlay/%.o,menu menu_settings release updater): CXXFLAGS += -Os

# for vector instructions
build/overlay/src/common/raster.o: CXXFLAGS += -O3

# ---- tests

TESTS       := $(patsubst %.cpp,build/check/%,$(wildcard tests/*/*_test.cpp tests/*/*/*_test.cpp))

# what each one tests. overlay_test includes main.cpp and menu.cpp
UI          := src/common/keyboard.cpp src/common/ui.cpp $(IMGUI)
CHEATS      := plugins/cheats/cheats.cpp plugins/cheats/code_file.cpp plugins/cheats/code_list.cpp $(patsubst %,plugins/cheats/helper/%.cpp,codes patches search)
FTP         := $(patsubst %,plugins/ftp/%.cpp,files ring server session)
BACKUPS     := $(patsubst %,plugins/save-backups/%.cpp,backups files owners saves settings)
PICTURE     := src/overlay/plugin_picture.cpp src/common/picture.cpp src/common/raster.cpp
build/check/tests/backends/ounce_test:           $(call objects,check,backends/imgui_impl_ounce.cpp $(IMGUI))
build/check/tests/include/theme_test:            $(call objects,check,$(UI))
build/check/tests/plugins/cheats/cheats_test:    $(call objects,check,$(CHEATS))
build/check/tests/plugins/cheats/codes_test:     $(call objects,check,$(CHEATS))
build/check/tests/plugins/cheats/install_test:   $(call objects,check,plugins/cheats/install.cpp src/plugin/log.cpp)
build/check/tests/plugins/cheats/keys_test:      $(call objects,check,plugins/cheats/helper/keys.cpp)
build/check/tests/plugins/cheats/menu_test:      $(call objects,check,$(CHEATS) $(UI))
build/check/tests/plugins/fps/counter_test:      $(call objects,check,plugins/fps/game_stats.cpp src/plugin/game.cpp)
build/check/tests/plugins/fps/game_counter_test: 
build/check/tests/plugins/fps/game_stats_test:   $(call objects,check,plugins/fps/game_stats.cpp src/plugin/game.cpp)
build/check/tests/plugins/fps/hud_test:          $(call objects,check,plugins/fps/frame_times.cpp plugins/fps/hud.cpp $(UI))
build/check/tests/plugins/fps/menu_test:         $(call objects,check,plugins/fps/frame_times.cpp plugins/fps/hud.cpp plugins/fps/settings.cpp $(UI))
build/check/tests/plugins/fps/sampler_test:      $(call objects,check,plugins/fps/frame_times.cpp plugins/fps/sampler.cpp)
build/check/tests/plugins/fps/settings_test:     $(call objects,check,plugins/fps/settings.cpp)
build/check/tests/plugins/fps/system_stats_test: $(call objects,check,plugins/fps/system_stats.cpp)
build/check/tests/plugins/ftp/menu_test:         $(call objects,check,plugins/ftp/settings.cpp $(UI))
build/check/tests/plugins/ftp/server_test:       $(call objects,check,$(FTP))
build/check/tests/plugins/ftp/settings_test:     $(call objects,check,plugins/ftp/settings.cpp)
build/check/tests/plugins/game-tuner/menu_test:  $(call objects,check,$(UI))
build/check/tests/plugins/game-tuner/modules_test:
build/check/tests/plugins/game-tuner/patches_test: $(call objects,check,plugins/game-tuner/patches.cpp src/plugin/game.cpp)
build/check/tests/plugins/game-tuner/speed_test: $(call objects,check,plugins/game-tuner/speed.cpp src/plugin/game.cpp)
build/check/tests/plugins/mods/menu_test:        $(call objects,check,plugins/mods/files.cpp plugins/mods/mods.cpp src/plugin/log.cpp src/plugin/running_game.cpp $(UI))
build/check/tests/plugins/mods/mods_test:        $(call objects,check,plugins/cheats/install.cpp)
build/check/tests/plugins/mods/patches_test:     $(call objects,check,plugins/mods/patches.cpp src/plugin/game.cpp)
build/check/tests/plugins/plugins/menu_test:     $(call objects,check,plugins/plugins/manager.cpp src/plugin/log.cpp $(UI))
build/check/tests/plugins/save-backups/backups_test: $(call objects,check,$(BACKUPS))
build/check/tests/plugins/save-backups/menu_test: $(call objects,check,$(BACKUPS) $(UI))
build/check/tests/src/common/keyboard_test:      $(call objects,check,$(UI))
build/check/tests/src/common/raster_test:        $(call objects,check,src/common/raster.cpp $(EXAMPLE_UI))
build/check/tests/src/overlay/overlay_test:      $(call objects,check,src/overlay/menu_fade.cpp src/overlay/notifications.cpp src/overlay/plugins.cpp src/overlay/menu_settings.cpp src/overlay/strips.cpp src/plugin/control.cpp $(PICTURE) $(UI) imgui_demo.cpp)
build/check/tests/src/overlay/mouse_test:        $(call objects,check,src/overlay/mouse.cpp)
build/check/tests/src/overlay/picture_test:      $(call objects,check,$(PICTURE) $(EXAMPLE_UI))
build/check/tests/src/overlay/release_test:      $(call objects,check,src/overlay/release.cpp src/common/inflate.cpp)
build/check/tests/src/overlay/screen_test:       $(call objects,check,src/overlay/screen.cpp)
build/check/tests/src/overlay/strips_test:       $(call objects,check,src/overlay/strips.cpp src/common/raster.cpp $(EXAMPLE_UI))
build/check/tests/src/overlay/system_test:       $(call objects,check,src/overlay/system.cpp)
build/check/tests/src/overlay/updater_test:      $(call objects,check,$(patsubst %,src/overlay/%.cpp,release updater menu_settings) src/common/inflate.cpp src/plugin/log.cpp src/plugin/settings.cpp)
build/check/tests/src/session/session_test:      $(call objects,check,src/plugin/session.cpp)
build/check/tests/src/mod/hooks_test:            $(call objects,check,src/mod/hooks.cpp src/mod/link.cpp src/mod/service.cpp src/common/link.cpp src/common/notify.cpp)
build/check/tests/src/mod/log_test:              $(call objects,check,src/mod/log.cpp src/mod/log_window.cpp $(UI))
build/check/tests/src/mod/memory_viewer_test:    $(call objects,check,src/mod/memory_viewer.cpp $(UI))
build/check/tests/src/mod/mod_test:              $(call objects,check,src/mod/fonts.cpp src/mod/input.cpp src/mod/links.cpp src/mod/log.cpp src/mod/mod.cpp src/mod/mouse.cpp src/mod/service.cpp src/mod/touch.cpp backends/imgui_impl_nvn.cpp src/common/draw.cpp src/common/picture.cpp src/common/raster.cpp $(UI))
build/check/tests/src/files/files_test:          $(call objects,check,src/mod/files.cpp src/mod/log.cpp src/mod/log_file.cpp src/mod/settings.cpp)
build/check/tests/src/plugin/game_names_test:    $(call objects,check,src/plugin/game_names.cpp src/common/inflate.cpp)
build/check/tests/src/plugin/heap_test:          $(call objects,check,src/plugin/heap.cpp)
build/check/tests/src/plugin/plugin_test:        $(call objects,check,src/plugin/control.cpp src/plugin/image.cpp src/plugin/link.cpp src/plugin/plugin.cpp src/plugin/system_fonts.cpp src/common/draw.cpp src/common/link.cpp src/common/notify.cpp $(PICTURE) $(UI))

check: $(TESTS:%=%.run)

.PHONY: $(TESTS:%=%.run)
$(TESTS:%=%.run): %.run: %
	@echo "$<"; $<

# with pie, asan sometimes fails to start on linux
$(TESTS): %: %.o
	$(HOSTCXX) $(HOSTFLAGS) -no-pie $^ -o $@

# the updater's tests expect 0.10.0, so this doesn't change with APP_VERSION
# the backends and the ftp server have fake consoles of their own, and the session and files tests use the real libounce headers
FAKES        = -std=gnu++20 $(USER_CONFIG) -DAPP_VERSION='"0.10.0"' -Itests/console -Iinclude -Isrc/common -Isrc/overlay -Isrc/plugin -Iplugins/fps -Iplugins/cheats
build/check/src/overlay/updater.o $(patsubst %,build/check/tests/src/overlay/%_test.o,overlay updater): FAKES += -Iexamples/app/common -Iexamples/app/download
build/check/backends/imgui_impl_ounce.o build/check/tests/backends/%.o: FAKES = -std=gnu++17 -Itests/backends -Ibackends
$(call objects,check,$(FTP)) build/check/tests/plugins/ftp/server_test.o: FAKES = -std=gnu++20 -Itests/plugins/ftp -Iinclude -Isrc/common -Isrc/plugin
build/check/src/mod/%.o build/check/backends/imgui_impl_nvn.o build/check/tests/src/mod/%.o: FAKES += -Isrc/mod -Ibackends
build/check/src/plugin/session.o build/check/tests/src/session/%.o: FAKES = -std=gnu++20 -Itests/src/session -Isrc/plugin -I$(LIBNX)/include
build/check/src/mod/files.o build/check/src/mod/log_file.o build/check/src/mod/settings.o build/check/tests/src/files/%.o: FAKES = -std=gnu++20 -Itests/src/files -Itests/console -Iinclude -Isrc/mod -I$(LIBNX)/include

build/check/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(HOSTCXX) -MMD -MP $(FAKES) -I$(IMGUI_DIR) $(HOSTFLAGS) -c $< -o $@

# ---- shaders. needs uam2, those built with uam (switch 1) load without an error but don't work

# $(1) is a header with the shaders $(2). the empty line is for foreach
define EMBED_SHADERS
	{ echo '// generated by "make shaders", do not edit'; echo '#pragma once'; \
	for shader in $(2); do \
		echo "static const unsigned char $$(basename $$shader .dksh)_dksh[] = {"; \
		od -An -v -tu1 -w24 $$shader | sed 's/  */,/g;s/^,//;s/$$/,/'; \
		echo '};'; \
	done; } > build/shaders.h
	mv build/shaders.h $(1)

endef

IMGUI_SHADERS := build/shaders/imgui_vsh.dksh build/shaders/imgui_fsh.dksh
IMAGE_SHADER  := build/shaders/image_fsh.dksh
# examples with .glsl files get a shaders.h next to them
SHADER_DIRS   := $(sort $(dir $(wildcard examples/app/*/*.glsl examples/mod/*/*.glsl)))
dksh_files     = $(patsubst %.glsl,build/%.dksh,$(wildcard $(1)*_vsh.glsl $(1)*_fsh.glsl))

shaders: $(IMGUI_SHADERS) $(IMAGE_SHADER) $(foreach dir,$(SHADER_DIRS),$(call dksh_files,$(dir)))
	$(call EMBED_SHADERS,backends/imgui_impl_drako3d_shaders.h,$(IMGUI_SHADERS))
	$(call EMBED_SHADERS,backends/imgui_impl_nvn_shaders.h,$(IMAGE_SHADER))
	$(foreach dir,$(SHADER_DIRS),$(call EMBED_SHADERS,$(dir)shaders.h,$(call dksh_files,$(dir))))

build/%_vsh.dksh: %_vsh.glsl
	@mkdir -p $(@D)
	uam2 -s vert -o $@ $<

build/%_fsh.dksh: %_fsh.glsl
	@mkdir -p $(@D)
	uam2 -s frag -o $@ $<

clean:
	rm -rf build dist

-include $(shell find build -name '*.d' 2>/dev/null)
