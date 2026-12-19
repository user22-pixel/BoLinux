/* BoLinux - terminal: modo bruto e leitura de teclas (libterminal.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libterminal.bib dentro do
 * BoLinux.img. Usada pelo boinstall e pelo sergra.
 */
#ifndef BOLINUX_TERMINAL_H
#define BOLINUX_TERMINAL_H

/* Teclas reconhecidas pela leitura em modo bruto. */
enum {
    TECLA_DESCONHECIDA = 0,
    TECLA_CIMA,
    TECLA_BAIXO,
    TECLA_ENTER,
    TECLA_SAIR,
    TECLA_ESC
};

/* Ativa o modo sem eco/canônico no descritor. Retorna 0 em sucesso.
 * A configuração original é guardada e restaurada por terminal_modo_normal. */
int terminal_modo_bruto(int descritor);
void terminal_modo_normal(int descritor);

/* Limpa a tela (sequência ANSI) e descarrega a saída. */
void terminal_limpar(void);

/* Lê uma tecla em modo bruto; setas viram TECLA_CIMA/TECLA_BAIXO. */
int terminal_ler_tecla(int descritor);

#endif /* BOLINUX_TERMINAL_H */
