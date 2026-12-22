# 3.7: lancador pequeno (memory card) -> abre o PS2 Console do pendrive
EE_BIN = lancador.elf
EE_OBJS = main.o irx.o
EE_LDFLAGS += -s
EE_LIBS = -lfileXio -lpatches -lelf-loader -lc
EE_CFLAGS += -Os -Wall
IRXS = iomanX fileXio usbd bdm bdmfs_fatfs usbmass_bd

all: $(EE_BIN)

irx.o: irx.c
irx.c:
	rm -f irx.c
	for m in $(IRXS); do bin2c $(PS2SDK)/iop/irx/$$m.irx $$m.c $${m}_irx && cat $$m.c >> irx.c && rm $$m.c; done

clean:
	rm -f *.o irx.c *.elf

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
