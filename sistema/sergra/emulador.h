/* BoLinux - emulador: tela de texto da janela do sergra.
 *
 * Guarda as linhas escritas pelo programa que roda dentro da janela
 * (o bolsh) e entende as sequências de controle básicas de terminal
 * (\n, \r, \b, \t e ESC [ ...). A saída é texto UTF-8 (o console do
 * BoLinux é UTF-8): cada célula guarda um code point Unicode, e quem
 * desenha resolve o code point para o glifo da fonte. A janela decide
 * quantas colunas e linhas ficam visíveis; o histórico é mantido e rola
 * quando enche.
 */
#ifndef BOLINUX_EMULADOR_H
#define BOLINUX_EMULADOR_H

#include <stdint.h>

#define EMU_COLUNAS_MAX 256
#define EMU_LINHAS_MAX  200

typedef struct Emulador {
    uint32_t celulas[EMU_LINHAS_MAX][EMU_COLUNAS_MAX];
    int colunas;               /* colunas visíveis */
    int linhas;                /* linhas visíveis */
    int cursor_linha;          /* posição lógica do cursor no histórico */
    int cursor_coluna;
    int quebra_pendente;       /* última coluna escrita: quebra no próximo */
    int topo;                  /* primeira linha do histórico exibida */
    int seguir;                /* 1 = acompanha a saída; 0 = rolagem manual */

    /* Montagem das sequências de escape (ESC [ parâmetros letra). */
    int estado;
    int parametros[4];
    int total_parametros;
    int parametro_atual;
    int tem_parametro;

    /* Bytes de um caractere UTF-8 ainda incompleto entre leituras. */
    unsigned char pendente[4];
    int total_pendente;
} Emulador;

/* Prepara a tela com o tamanho visível informado. */
void emu_iniciar(Emulador *emu, int colunas, int linhas);

/* Ajusta o tamanho visível (a janela mudou de tamanho). */
void emu_redimensionar(Emulador *emu, int colunas, int linhas);

/* Consome a saída do programa: texto UTF-8 e sequências de controle. */
void emu_escrever(Emulador *emu, const char *dados, int quantidade);

/* Code point exibido em uma célula visível (linha 0 .. linhas-1).
 * Células vazias devolvem espaço (U+0020). */
uint32_t emu_caractere(const Emulador *emu, int linha, int coluna);

/* Posição do cursor na área visível, ou -1 se estiver fora dela. */
int emu_cursor_linha(const Emulador *emu);
int emu_cursor_coluna(const Emulador *emu);

/* Rola o histórico exibido (negativo = para cima). Ao chegar ao fim,
 * volta a acompanhar a saída. Devolve 1 quando a posição mudou. */
int emu_rolar(Emulador *emu, int linhas);

/* Primeira linha exibida e total de linhas com conteúdo. */
int emu_topo(const Emulador *emu);
int emu_total(const Emulador *emu);

#endif /* BOLINUX_EMULADOR_H */
