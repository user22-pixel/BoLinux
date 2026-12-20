/* BoIniciar - localização do dispositivo de inicialização.
 *
 * Percorre todos os dispositivos de bloco que o firmware expõe e testa se
 * algum contém um UltraFS válido com a estrutura de inicialização do
 * BoLinux. Nenhuma partição FAT é exigida: o UltraFS pode começar no início
 * do dispositivo ou logo após uma área de boot antiga.
 */
#include "boiniciar.h"
#include "dispositivo.h"

#define DESLOCAMENTO_BOOT_ANTIGO (16ULL * 1024 * 1024)

static int volume_util(ufs_leitor *leitor)
{
    return ufs_existe(leitor, "/inicio/boiniciar.conf") ||
           ufs_existe(leitor, "/inicio/vmlinuz") ||
           ufs_existe(leitor, "/iniciar");
}

static int testar(dispositivo_boot *dispositivo, EFI_HANDLE handle,
                  EFI_BLOCK_IO_PROTOCOL *bloqueio, uint64_t deslocamento)
{
    if (ufs_montar(&dispositivo->leitor, bloqueio, deslocamento) != 0)
        return 0;
    if (!volume_util(&dispositivo->leitor)) {
        ufs_desmontar(&dispositivo->leitor);
        return 0;
    }

    dispositivo->handle = handle;
    dispositivo->bloqueio = bloqueio;
    dispositivo->deslocamento = deslocamento;
    return 1;
}

/* Conecta todos os controladores: garante que os drivers de disco (IDE,
 * SATA, USB...) já foram ligados quando o bootloader é executado antes do
 * restante do boot do firmware (caso do QEMU com -kernel). */
static void conectar_tudo(void)
{
    EFI_HANDLE *handles = NULL;
    UINTN quantidade = 0;
    UINTN i;

    if (!efi_sucesso(efi_st->BootServices->LocateHandleBuffer(
            ByProtocol, (EFI_GUID *)&efi_guid_device_path, NULL,
            &quantidade, &handles)) || handles == NULL)
        return;

    for (i = 0; i < quantidade; i++)
        efi_st->BootServices->ConnectController(handles[i], NULL, NULL, TRUE);

    efi_liberar(handles);
}

int dispositivo_procurar(dispositivo_boot *saida)
{
    EFI_HANDLE *handles = NULL;
    UINTN quantidade = 0;
    EFI_STATUS estado;
    UINTN i;

    memset(saida, 0, sizeof *saida);

    conectar_tudo();

    estado = efi_st->BootServices->LocateHandleBuffer(
        ByProtocol, (EFI_GUID *)&efi_guid_block_io, NULL, &quantidade, &handles);
    if (!efi_sucesso(estado) || handles == NULL)
        return -1;

    for (i = 0; i < quantidade; i++) {
        EFI_BLOCK_IO_PROTOCOL *bloqueio = NULL;
        EFI_BLOCK_IO_MEDIA *midia;
        uint64_t tamanho;

        if (!efi_sucesso(efi_obter_protocolo(handles[i],
                                            &efi_guid_block_io,
                                            (void **)&bloqueio)) ||
            bloqueio == NULL)
            continue;

        midia = bloqueio->Media;
        if (midia == NULL || midia->TamanhoBloco == 0 || midia->UltimoBloco == 0)
            continue;

        tamanho = (uint64_t)(midia->UltimoBloco + 1) * midia->TamanhoBloco;

        /* UltraFS no início do dispositivo (layout atual). */
        if (testar(saida, handles[i], bloqueio, 0))
            goto achado;

        /* Compatibilidade: imagem antiga com área FAT de 16 MiB antes do
         * UltraFS. O leitor continua sem depender de FAT. */
        if (tamanho > DESLOCAMENTO_BOOT_ANTIGO + 1024 * 1024 &&
            testar(saida, handles[i], bloqueio, DESLOCAMENTO_BOOT_ANTIGO))
            goto achado;
    }

    efi_liberar(handles);
    return -1;

achado:
    efi_liberar(handles);
    return 0;
}
