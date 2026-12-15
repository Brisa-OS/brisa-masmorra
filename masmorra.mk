MASMORRA_VERSION = 2.0
MASMORRA_SITE = $(BR2_EXTERNAL_AINOL_PATH)/package/masmorra/src
MASMORRA_SITE_METHOD = local
# código: GPL-3.0+ (como os outros pacotes nossos); arte (tiles.png): Kenney "Tiny Dungeon" 1.0, CC0
MASMORRA_LICENSE = GPL-3.0+, CC0-1.0 (arte)
MASMORRA_LICENSE_FILES = LICENCA-ARTE.txt
MASMORRA_DEPENDENCIES = xlib_libX11 cairo
define MASMORRA_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) -std=gnu99 -O2 -Wall -I$(BR2_EXTERNAL_AINOL_PATH)/package/comum -o $(@D)/masmorra $(@D)/masmorra.c \
		$$($(PKG_CONFIG_HOST_BINARY) --cflags --libs cairo cairo-xlib x11) -lm $(TARGET_LDFLAGS)
endef
define MASMORRA_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/masmorra $(TARGET_DIR)/usr/bin/masmorra
	$(INSTALL) -D -m 0644 $(@D)/tiles.png $(TARGET_DIR)/usr/share/masmorra/tiles.png
	$(INSTALL) -D -m 0644 $(@D)/LICENCA-ARTE.txt $(TARGET_DIR)/usr/share/masmorra/LICENCA-ARTE.txt
endef
$(eval $(generic-package))
