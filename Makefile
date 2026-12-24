MODULE_NAME = cluster
C_CODE = main.c machines.c packet.c link.c programs.c
ASM_CODE =
CLEAN =
ALL_TARGETS =

LDOPTS = $(STAGING)/lib/libudp.a $(STAGING)/lib/libauth.a
ALL_OBJS = $(STAGING)/lib/libudp.a $(STAGING)/lib/libauth.a

include $(BUILD_HELPERS)/Makefile.user
