/* BoIniciar - log de diagnóstico na ESP.
 *
 * Grava BOINICIAR.LOG na raiz do volume de onde o BoIniciar foi carregado,
 * usando o sistema de arquivos do próprio firmware. Cada linha é
 * sincronizada, então o arquivo sobrevive mesmo se o boot travar em
 * seguida. É o canal de diagnóstico para hardware real.
 */
#include "boiniciar.h"
#include "log.h"

static EFI_FILE_PROTOCOL *log_arquivo;

void log_iniciar(void)
{
    EFI_LOADED_IMAGE_PROTOCOL *imagem = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *fs = NULL;
    EFI_FILE_PROTOCOL *raiz = NULL;
    EFI_FILE_PROTOCOL *arquivo = NULL;

    log_arquivo = NULL;

    if (!efi_sucesso(efi_obter_protocolo(efi_imagem, &efi_guid_loaded_image,
                                        (void **)&imagem)) || imagem == NULL)
        return;
    if (imagem->HandleDispositivo == NULL)
        return;
    if (!efi_sucesso(efi_obter_protocolo(imagem->HandleDispositivo,
                                        &efi_guid_simple_file_system,
                                        (void **)&fs)) || fs == NULL)
        return;
    if (!efi_sucesso(fs->AbrirVolume(fs, &raiz)) || raiz == NULL)
        return;

    /* Apaga o log do boot anterior, se existir. */
    if (efi_sucesso(raiz->Abrir(raiz, &arquivo, L"\\BOINICIAR.LOG",
                               EFI_FILE_MODO_LER | EFI_FILE_MODO_GRAVAR, 0)) &&
        arquivo != NULL)
        arquivo->Apagar(arquivo);

    if (!efi_sucesso(raiz->Abrir(raiz, &log_arquivo, L"\\BOINICIAR.LOG",
                                EFI_FILE_MODO_CRIAR | EFI_FILE_MODO_LER |
                                EFI_FILE_MODO_GRAVAR, 0)))
        log_arquivo = NULL;
}

void log_escrever(const char *texto)
{
    CHAR16 buffer[240];
    UINTN i = 0;
    UINTN tamanho;

    if (log_arquivo == NULL)
        return;

    while (texto[i] != '\0' && i < 230) {
        buffer[i] = (CHAR16)(unsigned char)texto[i];
        i++;
    }
    buffer[i++] = '\r';
    buffer[i++] = '\n';
    tamanho = i * sizeof(CHAR16);

    log_arquivo->Escrever(log_arquivo, &tamanho, buffer);
    log_arquivo->Sincronizar(log_arquivo);
}
