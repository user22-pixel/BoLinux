/* BoIniciar - teste do leitor UltraFS no host.
 *
 * Um EFI_BLOCK_IO_PROTOCOL falso, apoiado em um arquivo comum, permite ao
 * mesmo código que roda no firmware montar um UltraFS de teste e ler um
 * arquivo. Exercita também o caminho de blocos lógicos de 512 bytes.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "efi/efi.h"
#include "ufs_leitor.h"
#include "boiniciar.h"

/* Sem tabela do sistema neste teste: a alocação é feita com malloc, mas um
 * par de serviços falso permite exercitar também o cache em páginas. */
EFI_SYSTEM_TABLE *efi_st;
EFI_HANDLE efi_imagem;

static EFI_BOOT_SERVICES servicos_falsos;
static EFI_SYSTEM_TABLE tabela_falsa;

static EFI_STATUS EFIAPI falso_alocar_paginas(EFI_ALLOCATE_TYPE tipo,
                                             EFI_MEMORY_TYPE tipo_memoria,
                                             UINTN paginas,
                                             EFI_PHYSICAL_ADDRESS *memoria)
{
    void *ponteiro = NULL;

    (void)tipo; (void)tipo_memoria;
    if (posix_memalign(&ponteiro, 4096, paginas * 4096) != 0)
        return EFI_OUT_OF_RESOURCES;
    memset(ponteiro, 0, paginas * 4096);
    *memoria = (EFI_PHYSICAL_ADDRESS)(uintptr_t)ponteiro;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI falso_liberar_paginas(EFI_PHYSICAL_ADDRESS memoria,
                                              UINTN paginas)
{
    (void)paginas;
    free((void *)(uintptr_t)memoria);
    return EFI_SUCCESS;
}

static void usar_cache(int ativo)
{
    memset(&servicos_falsos, 0, sizeof servicos_falsos);
    memset(&tabela_falsa, 0, sizeof tabela_falsa);
    servicos_falsos.AllocatePages = falso_alocar_paginas;
    servicos_falsos.FreePages = falso_liberar_paginas;
    tabela_falsa.BootServices = &servicos_falsos;
    efi_st = ativo ? &tabela_falsa : NULL;
}

EFI_STATUS efi_alocar(UINTN tamanho, void **saida)
{
    *saida = malloc(tamanho);
    return *saida != NULL ? EFI_SUCCESS : EFI_OUT_OF_RESOURCES;
}

void efi_liberar(void *ponteiro)
{
    free(ponteiro);
}

typedef struct {
    int descritor;
    EFI_BLOCK_IO_MEDIA midia;
    EFI_BLOCK_IO_PROTOCOL io;
} DispositivoFalso;

static EFI_STATUS EFIAPI falso_reset(EFI_BLOCK_IO_PROTOCOL *this, BOOLEAN verificar)
{
    (void)this;
    (void)verificar;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI falso_ler(EFI_BLOCK_IO_PROTOCOL *this, UINT32 id,
                                  UINT64 lba, UINTN tamanho, void *buffer)
{
    DispositivoFalso *d = (DispositivoFalso *)((char *)this -
                                               offsetof(DispositivoFalso, io));
    ssize_t lidos;

    (void)id;
    lidos = pread(d->descritor, buffer, tamanho,
                  (off_t)(lba * d->midia.TamanhoBloco));
    if (lidos != (ssize_t)tamanho)
        return EFI_DEVICE_ERROR;
    return EFI_SUCCESS;
}

static EFI_STATUS EFIAPI falso_escrever(EFI_BLOCK_IO_PROTOCOL *this, UINT32 id,
                                       UINT64 lba, UINTN tamanho, void *buffer)
{
    (void)this; (void)id; (void)lba; (void)tamanho; (void)buffer;
    return EFI_WRITE_PROTECTED;
}

static EFI_STATUS EFIAPI falso_sincronizar(EFI_BLOCK_IO_PROTOCOL *this)
{
    (void)this;
    return EFI_SUCCESS;
}

static int preparar_dispositivo(DispositivoFalso *d, const char *caminho,
                                unsigned tamanho_bloco)
{
    off_t tamanho;

    memset(d, 0, sizeof *d);
    d->descritor = open(caminho, O_RDONLY);
    if (d->descritor < 0) {
        perror(caminho);
        return -1;
    }
    tamanho = lseek(d->descritor, 0, SEEK_END);

    d->midia.MediaId = 1;
    d->midia.TamanhoBloco = tamanho_bloco;
    d->midia.UltimoBloco = (UINT64)(tamanho / (off_t)tamanho_bloco) - 1;

    d->io.Revisao = 1;
    d->io.Media = &d->midia;
    d->io.Reset = falso_reset;
    d->io.ReadBlocks = falso_ler;
    d->io.WriteBlocks = falso_escrever;
    d->io.FlushBlocks = falso_sincronizar;
    return 0;
}

static int falhas;

#define VERIFICAR(condicao, descricao)                                   \
    do {                                                                \
        if (condicao) {                                                 \
            printf("  [ OK ] %s\n", descricao);                          \
        } else {                                                        \
            printf("  [FALHA] %s\n", descricao);                         \
            falhas++;                                                   \
        }                                                               \
    } while (0)

int main(int argc, char **argv)
{
    const char *imagem = argc > 1 ? argv[1] : "teste.ufs";
    const char *kernel = "kernel-falso.txt";
    const char *config = "boiniciar-falso.conf";
    const char *conteudo_kernel = "conteudo do kernel de teste\n";
    const char *conteudo_config = "titulo = BoLinux\ntempo = 3\n";
    DispositivoFalso dispositivo;
    ufs_leitor leitor;
    void *dados = NULL;
    size_t tamanho = 0;
    char comando[512];

    FILE *f = fopen(kernel, "wb");
    fputs(conteudo_kernel, f);
    fclose(f);
    f = fopen(config, "wb");
    fputs(conteudo_config, f);
    fclose(f);

    if (argc > 1) {
        /* Imagem pronta: só monta e confere a estrutura de boot. */
        if (preparar_dispositivo(&dispositivo, imagem, 512) != 0)
            return 1;
        printf("Imagem fornecida (%s):\n", imagem);
        VERIFICAR(ufs_montar(&leitor, &dispositivo.io, 0) == 0,
                  "monta o volume UltraFS");
        VERIFICAR(ufs_existe(&leitor, "/inicio/vmlinuz") == 1,
                  "encontra /inicio/vmlinuz");
        VERIFICAR(ufs_existe(&leitor, "/inicio/boiniciar.conf") == 1,
                  "encontra /inicio/boiniciar.conf");
        dados = NULL;
        tamanho = 0;
        if (ufs_ler_arquivo(&leitor, "/inicio/boiniciar.conf", &dados, &tamanho) == 0) {
            printf("  [ OK ] lê a configuração antes do kernel (%lu bytes)\n",
                   (unsigned long)tamanho);
            efi_liberar(dados);
        } else {
            printf("  [FALHA] não conseguiu ler a configuração\n");
            falhas++;
        }
        dados = NULL;
        tamanho = 0;
        if (ufs_ler_arquivo(&leitor, "/inicio/vmlinuz", &dados, &tamanho) == 0) {
            printf("  [ OK ] lê o kernel (%lu bytes)\n",
                   (unsigned long)tamanho);
            VERIFICAR(tamanho > 1024 * 1024, "kernel com mais de 1 MiB");
            efi_liberar(dados);
        } else {
            printf("  [FALHA] não conseguiu ler o kernel\n");
            falhas++;
        }
        ufs_desmontar(&leitor);
        close(dispositivo.descritor);
        return falhas == 0 ? 0 : 1;
    }
    unlink(imagem);
    if (system("truncate -s 8M teste.ufs") != 0 ||
        system("../../UltraFS/bin/mkfs.ultrafs -q -L TESTE teste.ufs") != 0 ||
        system("../../UltraFS/bin/ultrafs mkdir -p teste.ufs /inicio") != 0 ||
        system("../../UltraFS/bin/ultrafs gravar teste.ufs kernel-falso.txt /inicio/vmlinuz") != 0 ||
        system("../../UltraFS/bin/ultrafs gravar teste.ufs boiniciar-falso.conf /inicio/boiniciar.conf") != 0) {
        printf("não foi possível preparar a imagem de teste\n");
        return 1;
    }

    /* Bloco lógico de 512 bytes: exercita a leitura em pedaços, com o
     * cache de leitura em páginas. */
    usar_cache(1);
    if (preparar_dispositivo(&dispositivo, imagem, 512) != 0)
        return 1;

    printf("Leitor UltraFS (bloco lógico 512):\n");
    VERIFICAR(ufs_montar(&leitor, &dispositivo.io, 0) == 0,
              "monta o volume UltraFS");
    VERIFICAR(ufs_existe(&leitor, "/inicio/vmlinuz") == 1,
              "encontra /inicio/vmlinuz");
    VERIFICAR(ufs_existe(&leitor, "/nao/existe") == 0,
              "não encontra caminho inexistente");
    VERIFICAR(ufs_ler_arquivo(&leitor, "/inicio/vmlinuz", &dados, &tamanho) == 0,
              "lê /inicio/vmlinuz");
    VERIFICAR(dados != NULL && tamanho == strlen(conteudo_kernel) &&
              memcmp(dados, conteudo_kernel, tamanho) == 0,
              "conteúdo do kernel idêntico");
    efi_liberar(dados);
    dados = NULL;

    VERIFICAR(ufs_ler_arquivo(&leitor, "/inicio/boiniciar.conf", &dados, &tamanho) == 0 &&
              tamanho == strlen(conteudo_config),
              "lê /inicio/boiniciar.conf");
    efi_liberar(dados);
    ufs_desmontar(&leitor);
    close(dispositivo.descritor);

    /* Bloco lógico de 4096 bytes: caminho direto. */
    if (preparar_dispositivo(&dispositivo, imagem, 4096) != 0)
        return 1;
    printf("Leitor UltraFS (bloco lógico 4096):\n");
    VERIFICAR(ufs_montar(&leitor, &dispositivo.io, 0) == 0,
              "monta o volume UltraFS");
    VERIFICAR(ufs_existe(&leitor, "/inicio/boiniciar.conf") == 1,
              "encontra /inicio/boiniciar.conf");
    ufs_desmontar(&leitor);
    close(dispositivo.descritor);

    /* Deslocamento: o UltraFS começa depois de 1 MiB de lixo. */
    snprintf(comando, sizeof comando,
             "dd if=/dev/zero of=deslocada.ufs bs=1M count=1 status=none && "
             "cat teste.ufs >> deslocada.ufs");
    if (system(comando) != 0)
        return 1;
    if (preparar_dispositivo(&dispositivo, "deslocada.ufs", 512) != 0)
        return 1;
    printf("Leitor UltraFS (deslocamento de 1 MiB):\n");
    VERIFICAR(ufs_montar(&leitor, &dispositivo.io, 1024 * 1024) == 0,
              "monta o volume com deslocamento");
    VERIFICAR(ufs_existe(&leitor, "/inicio/vmlinuz") == 1,
              "encontra o kernel com deslocamento");
    ufs_desmontar(&leitor);
    close(dispositivo.descritor);

    /* Assinatura inválida, sem cache (caminho direto do hospedeiro). */
    usar_cache(0);
    {
        const char *outro = "outro.bin";
        FILE *o = fopen(outro, "wb");
        fwrite("nao e um ultrafs", 1, 16, o);
        fclose(o);
        if (preparar_dispositivo(&dispositivo, outro, 512) != 0)
            return 1;
        printf("Validação:\n");
        VERIFICAR(ufs_montar(&leitor, &dispositivo.io, 0) != 0,
                  "recusa assinatura inválida");
        close(dispositivo.descritor);
        unlink(outro);
    }

    unlink(kernel);
    unlink(config);
    unlink(imagem);
    unlink("deslocada.ufs");

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n"
                       : "%d TESTE(S) FALHARAM\n", falhas);
    return falhas == 0 ? 0 : 1;
}
