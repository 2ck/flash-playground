SRC = main.cpp
OBJS = $(patsubst %.cpp, build/%.o, $(SRC))

CXXFLAGS = -g -O0 -std=c++23
# CXXFLAGS += -Wall -Wextra -Wpedantic -Wdeprecated-copy-dtor -Wno-unused-parameter
CXXFLAGS += -I littlefs -I spiffs/src -I. -I NF2FS/NF2FS_code -I yaffs2/core -I yaffs2/direct
CXXFLAGS += -MMD -MP


SPIFFS_SRC += 	spiffs/src/spiffs_cache.c \
				spiffs/src/spiffs_check.c \
				spiffs/src/spiffs_gc.c \
				spiffs/src/spiffs_hydrogen.c \
				spiffs/src/spiffs_nucleus.c

SPIFFS_OBJS = $(patsubst %.c, build/%.o, $(SPIFFS_SRC))
OBJS += $(SPIFFS_OBJS)

NF2FS_SRC +=	NF2FS/NF2FS_code/NF2FS.c \
				NF2FS/NF2FS_code/NF2FS_tree.c \
				NF2FS/NF2FS_code/NF2FS_rw.c \
				NF2FS/NF2FS_code/NF2FS_manage.c \
				NF2FS/NF2FS_code/NF2FS_file.c \
				NF2FS/NF2FS_code/NF2FS_dir.c \
				NF2FS/NF2FS_code/NF2FS_head.c

NF2FS_OBJS = $(patsubst %.c, build/%.o, $(NF2FS_SRC))
OBJS += $(NF2FS_OBJS)

YAFFS_SRC += $(wildcard yaffs2/direct/*.c)
YAFFS_SRC += yaffs_glue.c
YAFFS_OBJS = $(patsubst %.c, build/%.o, $(YAFFS_SRC))
OBJS += $(YAFFS_OBJS)

# for proper headers and defines without having to modify yaffs sources
YAFFSFLAGS += -D__rtems__
CFLAGS += $(YAFFSFLAGS)
CXXFLAGS += $(YAFFSFLAGS)

# FIXME
CXXFLAGS += -I/nix/store/5v1xkmawlabkcf0gy4v5jy708pz5lcya-yaml-cpp-0.8.0/include

CXXFLAGS += -IxxHash
LDFLAGS += xxHash/libxxhash.a

LIBFEC_SRC += libfec/rs.c
LIBFEC_OBJS = $(patsubst %.c, build/%.o, $(LIBFEC_SRC))
OBJS += $(LIBFEC_OBJS)
CFLAGS += -I libfec

DEPS = $(OBJS:.o=.d)

CFLAGS += -g -O0 -std=c99 -I. -I NF2FS/NF2FS_code -I yaffs2/core -I yaffs2/direct

LDFLAGS += -Llittlefs -llfs
LDFLAGS += -lcpptrace -ldwarf #-lz -lzstd -ldl
LDFLAGS += -lyaml-cpp

# BUG: unfixed NF2FS crashes without, because they sometimes use uninitialized
# malloc memory (that is likely 0) as the size for further allocations. With
# asan, all malloc-ed memory is filled with 0xbe, so those secondary allocations
# will be (more than) large enough.
CFLAGS += -fsanitize=address
LDFLAGS += -fsanitize=address

CXXFLAGS += -I R2F2 -I R2F2/ecc/bch
LDFLAGS += -LR2F2/build -lr2f2

OUT = flash-playground
all: $(OUT)

$(OUT): $(OBJS) | littlefs r2f2 xxhash
	mkdir -p build
	$(CXX) $^ $(LDFLAGS) -o build/$@

build/%.o: %.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

build/%.o: %.cpp
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

littlefs:
	make -C littlefs/ liblfs.a --eval CFLAGS+="-DLFS_DEFINES=../lfs_defines.h"

r2f2:
	make -C R2F2/ build/libr2f2.a --eval CFLAGS+="-DR2F2_LOG_LEVEL=LOGLV_INFO"

xxhash:
	make -C xxHash libxxhash.a

clean:
	rm -rf build

clean-all: clean
	make -C littlefs/ clean
	make -C R2F2/ clean

run: $(OUT)
	./build/$(OUT) $(ARGS)

docker-build:
	docker build . -t $(OUT)

docker-attach: docker-build
	docker run --rm -it $(OUT)

docker-run: docker-build
	docker run --rm -it $(OUT) /bin/sh -c "make -C src run"

-include $(DEPS)

.PHONY: all littlefs clean clean-all run docker-build docker-attach docker-run r2f2 xxhash
