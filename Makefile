MODULE_NAME = cluster
C_CODE = main.c machines.c packet.c link.c programs.c
ASM_CODE =
CLEAN =
ALL_TARGETS = test/clustertest.bin

# (a program to test it with)
INSTALL_BINS = test/clustertest.bin

LDOPTS = $(STAGING)/lib/libudp.a $(STAGING)/lib/libauth.a
ALL_OBJS = $(STAGING)/lib/libudp.a $(STAGING)/lib/libauth.a

include $(BUILD_HELPERS)/Makefile.user

test/clustertest.bin: FORCE
	$(Q)$(MAKE) -C test clustertest.bin

.PHONY: FORCE
