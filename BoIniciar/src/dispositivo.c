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

/* Texto da assinatura da partição no formato aceito pelo kernel em
 * root=PARTUUID=:
 *   GPT: GUID no formato 8-4-4-4-12 (ex.: 8c3efc1a-768b-6642-8d0c-89eb782f19f0)
 *   MBR: assinatura do disco e número da partição (ex.: 5f3a1b2c-02) */
static void assinatura_particao(const EFI_HARDDRIVE_DEVICE_PATH *disco,
                                char *saida, size_t tamanho)
{
    const UINT8 *s = disco->Assinatura;

    if (disco->FormatoParticao == 2) {
        unsigned int d1 = (unsigned)s[0] | (unsigned)s[1] << 8 |
                          (unsigned)s[2] << 16 | (unsigned)s[3] << 24;
        unsigned int d2 = (unsigned)s[4] | (unsigned)s[5] << 8;
        unsigned int d3 = (unsigned)s[6] | (unsigned)s[7] << 8;

        snprintf(saida, tamanho,
                 "%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                 d1, d2, d3, s[8], s[9],
                 s[10], s[11], s[12], s[13], s[14], s[15]);
    } else {
        unsigned int assinatura = (unsigned)s[0] | (unsigned)s[1] << 8 |
                                  (unsigned)s[2] << 16 | (unsigned)s[3] << 24;

        snprintf(saida, tamanho, "%08x-%02x", assinatura,
                 (unsigned)disco->NumeroParticao);
    }
}

/* Lê o caminho de dispositivo do handle e, se ele representa uma partição,
 * devolve o PARTUUID dela. Retorna 1 quando encontrou. */
static int raiz_do_dispositivo(EFI_HANDLE handle, char *saida, size_t tamanho)
{
    EFI_DEVICE_PATH_PROTOCOL *caminho = NULL;
    const UINT8 *no;

    saida[0] = '\0';

    if (!efi_sucesso(efi_obter_protocolo(handle, &efi_guid_device_path,
                                        (void **)&caminho)) || caminho == NULL)
        return 0;

    no = (const UINT8 *)caminho;
    for (;;) {
        UINT16 comprimento = (UINT16)(no[2] | no[3] << 8);

        if (no[0] == CAMINHO_DISPOSITIVO_FIM && no[1] == CAMINHO_FIM_SUBTIPO)
            break;
        if (comprimento < 4)
            break;

        if (no[0] == CAMINHO_DISPOSITIVO_MIDIA &&
            no[1] == CAMINHO_MIDIA_DISCO_RIGIDO &&
            comprimento >= TAMANHO_NO_DISCO_RIGIDO) {
            assinatura_particao((const EFI_HARDDRIVE_DEVICE_PATH *)no,
                                saida, tamanho);
            return saida[0] != '\0';
        }

        no += comprimento;
    }

    return 0;
}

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
    raiz_do_dispositivo(saida->handle, saida->raiz, sizeof saida->raiz);
    return 0;
}
