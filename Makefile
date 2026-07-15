# Cross-compile Wayland/Weston GLES2 app for ATK MPSoC (Mali-400)
#
#   source /opt/petalinux/2020.2/environment-setup-aarch64-xilinx-linux
#   make

TARGET   := triangle
SRCS     := triangle.c

PETALINUX_SDK ?= /opt/petalinux/2020.2
ENV_SETUP     := $(PETALINUX_SDK)/environment-setup-aarch64-xilinx-linux
SYSROOT       := $(PETALINUX_SDK)/sysroots/aarch64-xilinx-linux
WAYLAND_MALI  := $(SYSROOT)/usr/lib/wayland

ifeq ($(origin CC),environment)
else ifneq ($(wildcard $(ENV_SETUP)),)
  CC := bash -c 'source $(ENV_SETUP) && $$CC "$$@"' --
else
  CROSS_COMPILE ?= aarch64-linux-gnu-
  CC := $(CROSS_COMPILE)gcc
endif

CFLAGS  ?= -O2 -Wall -Wextra
CFLAGS  += -DWL_EGL_PLATFORM -DEGL_EGLEXT_PROTOTYPES -DGL_GLEXT_PROTOTYPES

# Prefer Wayland Mali backend over default X11 symlink in the SDK
LDFLAGS ?= -L$(WAYLAND_MALI) -Wl,-rpath-link,$(WAYLAND_MALI)
LIBS    ?= -lwayland-egl -lwayland-client -lEGL -lGLESv2 -lm

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) -o $@ $(SRCS) $(LDFLAGS) $(LIBS)
	@file $@ || true

clean:
	rm -f $(TARGET)
