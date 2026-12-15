.DEFAULT_GOAL := all

ifeq ($(strip $(DEVKITPPC)),)
$(error DEVKITPPC is unset. Open the devkitPro shell with the wii-dev toolchain installed)
endif

include $(DEVKITPPC)/wii_rules

DEPSDIR := build
ASSET_OBJECTS := build/rif_probe.o build/fastfile.o build/asset_reader.o build/asset_source.o \
                 build/scene_transform.o build/rif_topology.o build/media_decode.o build/rif_material.o \
                 build/sound_bank.o build/preview_camera.o build/rif_mesh_set.o build/rif_strategy.o build/rif_md5.o \
                 build/hierarchy_pose.o
ENGINE_OBJECTS := build/engine_maths.o build/engine_tables.o build/engine_math_platform.o \
                  build/engine_frame_time.o build/engine_initialize.o build/engine_level_collision.o \
                  build/engine_extents.o build/engine_player_motion.o build/engine_level_interaction.o \
                  build/engine_combat.o build/engine_alien.o
ENGINE_INCLUDES := -Iengine -I../3dc/include -I../3dc/win95 -I../3dc/avp
OBJECTS := build/main.o build/campaign_catalog.o build/preview.o build/preview_texture.o build/frame_profile.o \
           build/memory_wii.o build/audio_wii.o \
           $(ASSET_OBJECTS) $(ENGINE_OBJECTS)
TEST_OBJECTS := build/main_test.o build/rif_probe_test.o build/media_test.o build/rif_material_test.o \
                build/audio_wii.o build/audio_wii_test.o build/engine_test.o $(ASSET_OBJECTS) $(ENGINE_OBJECTS)
LD := $(CC)
CFLAGS := -std=gnu11 -O2 -g -Wall -Wextra $(MACHDEP) \
          -I$(LIBOGC_INC) $(foreach dir,$(PORTLIBS),-I$(dir)/include)
LDFLAGS := -g $(MACHDEP)
LIBPATHS := -L$(LIBOGC_LIB) $(foreach dir,$(PORTLIBS),-L$(dir)/lib)
LIBS := -lwiiuse -lbte -lfat -lasnd -logc -lm

.PHONY: all tests clean
all: boot.dol
tests: rif-tests.dol

boot.dol: boot.elf
boot.elf: $(OBJECTS)
rif-tests.dol: rif-tests.elf
rif-tests.elf: $(TEST_OBJECTS)

build/main_test.o: main.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -DAVP_RIF_SELF_TEST -MMD -MP -c $< -o $@

build/rif_probe_test.o: tests/rif_probe_test.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/media_test.o: tests/media_test.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/rif_material_test.o: tests/rif_material_test.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/audio_wii_test.o: tests/audio_wii_test.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/engine_maths.o: ../3dc/Maths.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ENGINE_INCLUDES) -fwrapv -ffp-contract=off -MMD -MP -c $< -o $@

build/engine_tables.o: ../3dc/TABLES.C | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ENGINE_INCLUDES) -x c -MMD -MP -c $< -o $@

build/engine_extents.o: ../3dc/avp/extents.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ENGINE_INCLUDES) -MMD -MP -c $< -o $@

build/rif_md5.o: ../3dc/win95/md5.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build/engine_test.o: tests/engine_test.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ENGINE_INCLUDES) -MMD -MP -c $< -o $@

build/engine_%.o: engine/%.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(ENGINE_INCLUDES) -ffp-contract=off -MMD -MP -c $< -o $@

build/%.o: %.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

build:
	mkdir -p $@

clean:
	rm -f boot.dol boot.elf rif-tests.dol rif-tests.elf \
	      $(OBJECTS) $(TEST_OBJECTS) $(OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d)

-include $(OBJECTS:.o=.d) $(TEST_OBJECTS:.o=.d)
