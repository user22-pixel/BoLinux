/* BoIniciar - ponto de entrada do bootloader próprio do BoLinux.
 *
 * Fluxo: inicializa a tela e a serial, localiza o volume UltraFS de
 * inicialização, lê /inicio/boiniciar.conf, apresenta o menu (aparência
 * clássica do SYSLINUX) e transfere o controle ao kernel Linux.
 */
#include "boiniciar.h"
#include "serial.h"
#include "tela.h"
#include "dispositivo.h"
#include "configuracao.h"
#include "carregador.h"

EFI_SYSTEM_TABLE *efi_st;
EFI_HANDLE        efi_imagem;

static void diagnostico(const char *texto)
{
    serial_imprimir(texto);
    serial_imprimir("\r\n");
    efi_imprimir_linha(texto);
}

static void mensagem_de_erro(const char *texto)
{
    diagnostico(texto);

    tela_limpar(ATTR(COR_CINZA_CLARO, COR_PRETO));
    tela_texto(2, 2, "BoIniciar", ATTR(COR_BRANCO, COR_PRETO));
    tela_texto(2, 3, "Falha ao iniciar o BoLinux:", ATTR(COR_VERMELHO_CLARO, COR_PRETO));
    tela_texto(2, 4, texto, ATTR(COR_CINZA_CLARO, COR_PRETO));
    tela_texto(2, 6, "O sistema reinicia em 5 segundos...", ATTR(COR_AMARELO, COR_PRETO));
    tela_atualizar();
    tela_esperar(5000);
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE imagem, EFI_SYSTEM_TABLE *st)
{
    dispositivo_boot dispositivo;
    configuracao_menu config;
    const entrada_menu *escolhida;
    void *dados = NULL;
    size_t tamanho = 0;
    EFI_STATUS estado;

    efi_st = st;
    efi_imagem = imagem;

    serial_iniciar();
    st->BootServices->SetWatchdogTimer(0, 0, 0, NULL);

    tela_iniciar(TELA_AUTO);
    diagnostico("BoIniciar " BOINICIAR_VERSAO " - bootloader do BoLinux (UEFI)");

    if (dispositivo_procurar(&dispositivo) != 0) {
        mensagem_de_erro("Nenhum volume UltraFS com o sistema BoLinux foi encontrado.");
        return EFI_NOT_FOUND;
    }

    {
        char aviso[160];
        snprintf(aviso, sizeof aviso,
                 "BoIniciar: UltraFS encontrado no dispositivo %p (deslocamento %lu).",
                 (void *)dispositivo.handle, (unsigned long)dispositivo.deslocamento);
        diagnostico(aviso);
    }

    if (ufs_ler_arquivo(&dispositivo.leitor, "/inicio/boiniciar.conf",
                        &dados, &tamanho) == 0) {
        configuracao_analisar(&config, dados);
        efi_liberar(dados);
    } else {
        configuracao_padrao(&config);
    }

    tela_iniciar(config.modo_tela);
    escolhida = menu_executar(&config);

    if (escolhida == NULL) {
        mensagem_de_erro("Nenhuma entrada de inicialização configurada.");
        return EFI_INVALID_PARAMETER;
    }

    estado = carregador_iniciar(escolhida, &dispositivo.leitor);
    mensagem_de_erro("O kernel não pôde ser iniciado.");
    return estado;
}
