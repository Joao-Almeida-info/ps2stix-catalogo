# PS2 Console nativo (C + gsKit). make            -> ps2console.elf
#                                    make DEMO=1     -> ps2console_demo.elf (emulador: jogos falsos, botoes sozinhos)
EE_BIN = ps2console.elf
ifeq ($(DEMO),1)
EE_BIN = ps2console_demo.elf
EE_CFLAGS += -DDEMO
endif
ifeq ($(DEMO),hd)
EE_BIN = ps2console_demohd.elf
EE_CFLAGS += -DDEMO -DDEMO_HD
endif
EE_OBJS = src/main.o irx.o
EE_INCS += -I$(GSKIT)/include -I$(PS2SDK)/ports/include -Isrc
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit_toolkit -lgskit -ldmakit -lpng -lz -ljpeg -lpad -lcdvd -lfileXio -lpatches -lelf-loader -lnetman -lps2ip -lpoweroff -laudsrv -lm -lc
EE_CFLAGS += -O2 -Wall

all: $(EE_BIN)

irx.o: irx.c

IRXS = iomanX fileXio usbd bdm bdmfs_fatfs usbmass_bd ps2dev9 netman smap poweroff audsrv

irx.c:
	rm -f irx.c
	for m in $(IRXS); do bin2c $(PS2SDK)/iop/irx/$$m.irx $$m.c $${m}_irx && cat $$m.c >> irx.c && rm $$m.c; done

clean:
	rm -f src/*.o irx.o irx.c *.elf

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
