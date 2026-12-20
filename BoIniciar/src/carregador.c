/* BoIniciar - carregamento do kernel Linux a partir do UltraFS.
 *
 * O kernel é lido do UltraFS, carregado como imagem EFI (o bzImage do Linux
 * traz o stub EFI) e iniciado com StartImage. A linha de comando é passada
 * em LoadOptions, exatamente como o kernel espera.
 */
#include "boiniciar.h"
#include "carregador.h"
#include "serial.h"
#include "tela.h"
#include "log.h"

static void imprimir(const char *texto)
{
    serial_imprimir(texto);
    serial_imprimir("\n");
    log_escrever(texto);
}

/* Mostra o andamento na tela do menu (abaixo da caixa), além da serial:
 * sem isso, um travamento e um carregamento lento ficam indistinguíveis. */
static void status(int linha, const char *texto)
{
    tela_preencher(0, linha, TELA_LARGURA, 1, ' ',
                   ATTR(COR_CINZA_CLARO, COR_PRETO));
    tela_texto(2, linha, texto, ATTR(COR_BRANCO, COR_PRETO));
    tela_atualizar();
    log_escrever(texto);
}

EFI_STATUS carregador_iniciar(const entrada_menu *entrada, ufs_leitor *leitor)
{
    EFI_BOOT_SERVICES *bs = efi_st->BootServices;
    EFI_LOADED_IMAGE_PROTOCOL *imagem_kernel = NULL;
    EFI_HANDLE kernel = NULL;
    void *dados = NULL;
    size_t tamanho = 0;
    void *opcoes = NULL;
    UINTN tamanho_opcoes = (UINTN)strlen(entrada->linha);
    UINTN tamanho_saida = 0;
    CHAR16 *saida = NULL;
    EFI_STATUS estado;

    imprimir("BoIniciar: lendo o kernel do UltraFS...");
    status(4, "Lendo o kernel do UltraFS...");
    if (ufs_ler_arquivo(leitor, entrada->kernel, &dados, &tamanho) != 0) {
        imprimir("BoIniciar: kernel não encontrado no UltraFS.");
        status(4, "Kernel não encontrado no UltraFS.");
        return EFI_NOT_FOUND;
    }
    {
        char aviso[96];
        snprintf(aviso, sizeof aviso, "BoIniciar: kernel lido (%lu bytes).",
                 (unsigned long)tamanho);
        imprimir(aviso);
        status(4, aviso + 11);
    }

    status(5, "Carregando a imagem EFI do kernel...");
    estado = bs->LoadImage(FALSE, efi_imagem, NULL, dados,
                           (UINTN)tamanho, &kernel);
    efi_liberar(dados);
    if (!efi_sucesso(estado)) {
        imprimir("BoIniciar: o kernel não pôde ser carregado como imagem EFI.");
        status(5, "Falha: o kernel não pôde ser carregado como imagem EFI.");
        return estado;
    }

    estado = bs->HandleProtocol(kernel, (EFI_GUID *)&efi_guid_loaded_image,
                                (void **)&imagem_kernel);
    if (!efi_sucesso(estado))
        return estado;

    /* A linha de comando do kernel vai em LoadOptions, em UTF-16 (CHAR16),
     * como o stub EFI do Linux espera. */
    if (tamanho_opcoes > 0) {
        CHAR16 *texto;
        UINTN i;

        if (!efi_sucesso(efi_alocar((tamanho_opcoes + 1) * sizeof(CHAR16),
                                   &opcoes)))
            return EFI_OUT_OF_RESOURCES;
        texto = opcoes;
        for (i = 0; i < tamanho_opcoes; i++)
            texto[i] = (CHAR16)(unsigned char)entrada->linha[i];
        texto[tamanho_opcoes] = 0;
        imagem_kernel->OpcoesCarga = opcoes;
        imagem_kernel->TamanhoOpcoesCarga =
            (UINT32)((tamanho_opcoes + 1) * sizeof(CHAR16));
    }

    imprimir("BoIniciar: iniciando o kernel...");
    status(6, "Iniciando o kernel...");
    estado = bs->StartImage(kernel, &tamanho_saida, &saida);

    /* StartImage só retorna se o kernel saiu ou falhou. */
    {
        char fim[160];
        snprintf(fim, sizeof fim, "O kernel retornou (status 0x%llx).",
                 (unsigned long long)estado);
        imprimir(fim);
        status(7, fim);
    }
    if (saida != NULL && tamanho_saida > 0) {
        serial_imprimir("BoIniciar: o kernel encerrou com mensagem: ");
        while (*saida != 0) {
            serial_escrever((char)*saida);
            saida++;
        }
        serial_imprimir("\n");
    }
    return estado;
}
