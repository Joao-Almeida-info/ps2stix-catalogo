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
EE_OBJS = src/main.o irx.o lancador.o
ifneq ($(DEMO),)
EE_OBJS += demo_art.o   # 3.0: capa, miniatura e print de exemplo (.psz) embutidos, para testar no emulador
endif
EE_INCS += -I$(GSKIT)/include -I$(PS2SDK)/ports/include -Isrc
EE_LDFLAGS += -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -s
EE_LIBS = -lgskit_toolkit -lgskit -ldmakit -lpng -lz -ljpeg -lpad -lcdvd -lfileXio -lmc -lpatches -lelf-loader -lnetman -lps2ip -lpoweroff -laudsrv -lm -lc
EE_CFLAGS += -O2 -Wall

all: $(EE_BIN)

irx.o: irx.c

# 3.7: o lancador pequeno vai embutido (o PS2 Console grava ele no memory card)
lancador.o: lancador.c
lancador.c:
	$(MAKE) -C lancador
	bin2c lancador/lancador.elf lancador.c lancador_elf

demo_art.c: demo/cov.psz demo/snap.psz demo/th.psz
	rm -f demo_art.c
	bin2c demo/cov.psz a.c demo_cov && cat a.c >> demo_art.c
	bin2c demo/snap.psz a.c demo_snap && cat a.c >> demo_art.c
	bin2c demo/th.psz a.c demo_th && cat a.c >> demo_art.c && rm -f a.c

IRXS = iomanX fileXio usbd bdm bdmfs_fatfs usbmass_bd ps2dev9 netman smap poweroff audsrv

irx.c:
	rm -f irx.c
	for m in $(IRXS); do bin2c $(PS2SDK)/iop/irx/$$m.irx $$m.c $${m}_irx && cat $$m.c >> irx.c && rm $$m.c; done

clean:
	rm -f src/*.o irx.o irx.c demo_art.o demo_art.c lancador.o lancador.c *.elf; $(MAKE) -C lancador clean

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
