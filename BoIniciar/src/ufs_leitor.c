/* BoIniciar - integração com o UltraFS.
 *
 * O núcleo portável do UltraFS (UltraFS/src) é reutilizado como biblioteca:
 * aqui é implementado o "hospedeiro" (ultrafs_host) sobre o protocolo de
 * bloco da UEFI, sempre em modo somente leitura. Nenhuma partição FAT é
 * necessária: o bootloader lê o UltraFS diretamente do disco.
 *
 * O hospedeiro mantém um cache de leitura à frente: o firmware lê um bloco
 * grande (dezenas de blocos UltraFS) por vez e o núcleo recebe cada bloco
 * de 4096 bytes direto do cache. Isso reduz muito o número de operações no
 * disco durante a carga do kernel.
 */
#include "boiniciar.h"
#include "ufs_leitor.h"

#define CACHE_BLOCOS 64u /* 64 x 4096 = 256 KiB */

static int host_ler_bloco(void *contexto, uint64_t bloco, void *destino)
{
    ufs_leitor *leitor = contexto;
    EFI_BLOCK_IO_PROTOCOL *io = leitor->bloqueio;
    EFI_BLOCK_IO_MEDIA *midia = io->Media;

    if (midia == NULL || midia->TamanhoBloco == 0 ||
        midia->TamanhoBloco > ULTRAFS_BLOCO)
        return UFS_ERRO_IO;

    /* Dentro do cache? */
    if (leitor->cache != NULL && bloco >= leitor->cache_inicio &&
        bloco < leitor->cache_inicio + leitor->cache_blocos) {
        memcpy(destino,
               leitor->cache + (bloco - leitor->cache_inicio) * ULTRAFS_BLOCO,
               ULTRAFS_BLOCO);
        return UFS_OK;
    }

    /* Enche o cache a partir de um limite alinhado. */
    if (leitor->cache != NULL) {
        uint64_t inicio = bloco & ~(uint64_t)(CACHE_BLOCOS - 1);
        uint64_t disponiveis =
            (uint64_t)(midia->UltimoBloco + 1) * midia->TamanhoBloco >
                    leitor->deslocamento
                ? ((uint64_t)(midia->UltimoBloco + 1) * midia->TamanhoBloco -
                   leitor->deslocamento) / ULTRAFS_BLOCO
                : 0;
        uint64_t blocos = disponiveis > inicio ? disponiveis - inicio : 0;
        uint64_t bytes, primeiro, quantidade;
        EFI_STATUS estado;

        if (blocos > CACHE_BLOCOS)
            blocos = CACHE_BLOCOS;

        leitor->cache_inicio = inicio;
        leitor->cache_blocos = 0;

        if (blocos == 0)
            return UFS_ERRO_IO;

        bytes = blocos * ULTRAFS_BLOCO;
        primeiro = (leitor->deslocamento + inicio * ULTRAFS_BLOCO) /
                   midia->TamanhoBloco;
        quantidade = bytes / midia->TamanhoBloco;

        if ((leitor->deslocamento + inicio * ULTRAFS_BLOCO) %
                    midia->TamanhoBloco != 0 ||
            bytes % midia->TamanhoBloco != 0)
            return UFS_ERRO_IO;

        if (primeiro + quantidade > midia->UltimoBloco + 1)
            quantidade = midia->UltimoBloco + 1 - primeiro;

        estado = io->ReadBlocks(io, midia->MediaId, primeiro,
                                quantidade * midia->TamanhoBloco, leitor->cache);
        if (!efi_sucesso(estado))
            return UFS_ERRO_IO;

        leitor->cache_blocos = quantidade * midia->TamanhoBloco /
                               ULTRAFS_BLOCO;

        if (bloco >= leitor->cache_inicio + leitor->cache_blocos) {
            /* Fim do dispositivo: completa o bloco pedido com zeros. */
            memset(destino, 0, ULTRAFS_BLOCO);
            return UFS_OK;
        }

        memcpy(destino,
               leitor->cache + (bloco - leitor->cache_inicio) * ULTRAFS_BLOCO,
               ULTRAFS_BLOCO);
        return UFS_OK;
    }

    /* Sem cache: lê bloco a bloco, respeitando o alinhamento exigido. */
    {
        uint64_t posicao = leitor->deslocamento + bloco * ULTRAFS_BLOCO;
        uint64_t restante = ULTRAFS_BLOCO;
        uint8_t *saida = destino;
        uint8_t temporario[ULTRAFS_BLOCO];

        while (restante > 0) {
            uint64_t lba = posicao / midia->TamanhoBloco;
            uint32_t dentro = (uint32_t)(posicao % midia->TamanhoBloco);
            uint32_t pedaco = (uint32_t)(midia->TamanhoBloco - dentro);
            EFI_STATUS estado;

            if (pedaco > restante)
                pedaco = (uint32_t)restante;

            if (lba > midia->UltimoBloco) {
                memset(saida, 0, pedaco);
            } else {
                estado = io->ReadBlocks(io, midia->MediaId, lba,
                                        midia->TamanhoBloco, temporario);
                if (!efi_sucesso(estado))
                    return UFS_ERRO_IO;
                memcpy(saida, temporario + dentro, pedaco);
            }

            saida += pedaco;
            posicao += pedaco;
            restante -= pedaco;
        }
    }
    return UFS_OK;
}

static int host_escrever_bloco(void *contexto, uint64_t bloco,
                               const void *origem)
{
    (void)contexto;
    (void)bloco;
    (void)origem;
    return UFS_ERRO_NAO_SUPORTADO; /* o bootloader nunca grava */
}

static int host_sincronizar(void *contexto)
{
    (void)contexto;
    return UFS_OK;
}

static void *host_alocar(void *contexto, size_t tamanho)
{
    void *memoria = NULL;

    (void)contexto;
    if (!efi_sucesso(efi_alocar((UINTN)tamanho, &memoria)))
        return NULL;
    return memoria;
}

static void host_liberar(void *contexto, void *ponteiro)
{
    (void)contexto;
    efi_liberar(ponteiro);
}

static uint64_t host_tamanho(void *contexto)
{
    ufs_leitor *leitor = contexto;
    EFI_BLOCK_IO_MEDIA *midia = leitor->bloqueio->Media;

    if (midia == NULL)
        return 0;
    return (uint64_t)(midia->UltimoBloco + 1) * midia->TamanhoBloco -
           leitor->deslocamento;
}

/* -------------------------------------------------------------------------
 * API pública
 * ------------------------------------------------------------------------- */
int ufs_montar(ufs_leitor *leitor, EFI_BLOCK_IO_PROTOCOL *bloqueio,
               uint64_t deslocamento)
{
    ultrafs_host host;
    EFI_PHYSICAL_ADDRESS cache = 0;
    EFI_STATUS estado;
    int resultado;

    memset(leitor, 0, sizeof *leitor);
    leitor->bloqueio = bloqueio;
    leitor->deslocamento = deslocamento;

    /* Cache em páginas: alinhamento de 4096 bytes, como o protocolo de
     * bloco pode exigir. Sem tabela do sistema (testes de host), o leitor
     * funciona no modo direto. */
    if (efi_st != NULL && efi_st->BootServices != NULL &&
        efi_st->BootServices->AllocatePages != NULL) {
        estado = efi_st->BootServices->AllocatePages(
            AllocateAnyPages, EfiLoaderData,
            (CACHE_BLOCOS * ULTRAFS_BLOCO) / 4096, &cache);
        if (efi_sucesso(estado))
            leitor->cache = (uint8_t *)(uintptr_t)cache;
    }
    leitor->cache_inicio = 0;
    leitor->cache_blocos = 0;

    host.contexto = leitor;
    host.ler_bloco = host_ler_bloco;
    host.escrever_bloco = host_escrever_bloco;
    host.sincronizar = host_sincronizar;
    host.alocar = host_alocar;
    host.liberar = host_liberar;
    host.relatar = NULL;
    host.tamanho = host_tamanho;

    resultado = ufs_volume_abrir(&leitor->volume, &host, 0 /* sem journal */);
    if (resultado != UFS_OK) {
        if (leitor->cache != NULL)
            efi_st->BootServices->FreePages(cache,
                (CACHE_BLOCOS * ULTRAFS_BLOCO) / 4096);
        leitor->cache = NULL;
        return resultado;
    }

    /* Nunca grava: nem recuperação de journal nem atualização de metadados. */
    leitor->volume.somente_leitura = 1;
    leitor->montado = 1;
    return 0;
}

void ufs_desmontar(ufs_leitor *leitor)
{
    if (leitor->montado) {
        ufs_volume_fechar(&leitor->volume);
        leitor->montado = 0;
    }
    if (leitor->cache != NULL) {
        efi_st->BootServices->FreePages(
            (EFI_PHYSICAL_ADDRESS)(uintptr_t)leitor->cache,
            (CACHE_BLOCOS * ULTRAFS_BLOCO) / 4096);
        leitor->cache = NULL;
    }
}

int ufs_existe(ufs_leitor *leitor, const char *caminho)
{
    uint64_t ino;

    if (!leitor->montado)
        return 0;
    return ufs_caminho_resolver(&leitor->volume, caminho, &ino) == UFS_OK;
}

int ufs_ler_arquivo(ufs_leitor *leitor, const char *caminho,
                    void **dados, size_t *tamanho)
{
    uint64_t ino;
    ultrafs_inode inode;
    void *buffer;
    size_t lidos = 0;
    int resultado;

    *dados = NULL;
    *tamanho = 0;

    if (!leitor->montado)
        return -1;

    resultado = ufs_caminho_resolver(&leitor->volume, caminho, &ino);
    if (resultado != UFS_OK)
        return -1;

    resultado = ufs_inode_ler(&leitor->volume, ino, &inode);
    if (resultado != UFS_OK)
        return -1;

    if ((ufs_le32(inode.modo) & UFS_S_IFMT) != UFS_S_IFREG)
        return -1;
    if (ufs_le64(inode.tamanho) == 0 || ufs_le64(inode.tamanho) > (16ULL << 20))
        return -1;

    if (!efi_sucesso(efi_alocar((UINTN)ufs_le64(inode.tamanho) + 1, &buffer)))
        return -1;

    resultado = ufs_arquivo_ler(&leitor->volume, ino, 0, buffer,
                               (size_t)ufs_le64(inode.tamanho), &lidos);
    if (resultado != UFS_OK || lidos != (size_t)ufs_le64(inode.tamanho)) {
        efi_liberar(buffer);
        return -1;
    }

    ((char *)buffer)[lidos] = '\0';
    *dados = buffer;
    *tamanho = lidos;
    return 0;
}
