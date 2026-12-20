/* BoIniciar - tela de texto de 80x25 sobre UEFI.
 *
 * O menu do BoIniciar é desenhado numa grade de 80 colunas por 25 linhas,
 * idêntica à do console clássico. A grade é apresentada:
 *  - graficamente pelo protocolo GOP, com a fonte 8x16 do console; ou
 *  - como texto ANSI na porta serial quando não há saída gráfica.
 */
#ifndef BOINICIAR_TELA_H
#define BOINICIAR_TELA_H

#include <stdint.h>

#define TELA_LARGURA 80
#define TELA_ALTURA  25

/* Cores no padrão VGA (atributo de texto clássico). */
enum {
    COR_PRETO = 0,
    COR_AZUL,
    COR_VERDE,
    COR_CIANO,
    COR_VERMELHO,
    COR_MAGENTA,
    COR_MARROM,
    COR_CINZA_CLARO,
    COR_CINZA_ESCURO,
    COR_AZUL_CLARO,
    COR_VERDE_CLARO,
    COR_CIANO_CLARO,
    COR_VERMELHO_CLARO,
    COR_MAGENTA_CLARO,
    COR_AMARELO,
    COR_BRANCO
};

#define ATTR(frente, fundo) ((uint8_t)(((frente) & 0x0F) | (((fundo) & 0x07) << 4)))

typedef enum {
    TECLA_NENHUMA = 0,
    TECLA_CIMA,
    TECLA_BAIXO,
    TECLA_ESQUERDA,
    TECLA_DIREITA,
    TECLA_PG_CIMA,
    TECLA_PG_BAIXO,
    TECLA_HOME,
    TECLA_FIM,
    TECLA_ENTER,
    TECLA_ESC,
    TECLA_OUTRA
} tecla;

/* Modos de apresentação: automático (GOP se existir), texto ou gráfico. */
enum { TELA_AUTO = 0, TELA_TEXTO, TELA_GRAFICO };

void tela_iniciar(int modo);
int  tela_grafica(void);
void tela_limpar(uint8_t atributo);
void tela_celula(int x, int y, char caractere, uint8_t atributo);
void tela_texto(int x, int y, const char *texto, uint8_t atributo);
void tela_preencher(int x, int y, int largura, int altura, char caractere,
                    uint8_t atributo);
void tela_atualizar(void);
void tela_esperar(int milissegundos);
int  tela_ler_tecla(tecla *saida);
void tela_cursor(int visivel);

#endif
