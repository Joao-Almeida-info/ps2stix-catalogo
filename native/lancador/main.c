// 3.7: lancador pequeno do PS2 Console (fica no memory card no lugar da copia inteira de ~2,3 MB).
// O FreeMcBoot (boot direto) e a volta do jogo pelo OPL abrem este arquivo; ele liga o pendrive e abre
// mass0:/APPS/PS2Console/ps2console.elf. Sem pendrive, volta para o menu do PS2.
#define NEWLIB_PORT_AWARE   // fileXio direto (pendrive mass0:)
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <sbv_patches.h>
#include <fileXio_rpc.h>
#include <elf-loader.h>
#include <unistd.h>
extern int LoadELFFromFileWithPartitionNoReset(const char *filename, const char *partition, int argc, char *argv[]);

#define IRX(n) extern unsigned char n##_irx[]; extern unsigned int size_##n##_irx;
IRX(iomanX) IRX(fileXio) IRX(usbd) IRX(bdm) IRX(bdmfs_fatfs) IRX(usbmass_bd)
#define LOAD(n) { int r; SifExecModuleBuffer(n##_irx, size_##n##_irx, 0, NULL, &r); }

int main(int argc, char *argv[]) {
    (void)argc; (void)argv;
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);
    SifLoadFileInit();
    SifInitIopHeap();
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();
    LOAD(iomanX) LOAD(fileXio)
    fileXioInit();
    LOAD(usbd) LOAD(bdm) LOAD(bdmfs_fatfs) LOAD(usbmass_bd)
    const char *elf = "mass0:/APPS/PS2Console/ps2console.elf";
    for (int i = 0; i < 200; i++) {   // ate 10 s esperando o pendrive
        int fd = fileXioOpen(elf, 1);
        if (fd >= 0) { fileXioClose(fd); usleep(200 * 1000); LoadELFFromFileWithPartitionNoReset(elf, NULL, 0, NULL); break; }
        usleep(50 * 1000);
    }
    LoadExecPS2("rom0:OSDSYS", 0, NULL);   // sem pendrive (ou nao abriu): menu do PS2
    return 0;
}
