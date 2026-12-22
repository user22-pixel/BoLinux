/* BoLinux - arquivos: gerenciador de arquivos do BoLinux.
 *
 * Janela gráfica do sergra com três áreas:
 *   Sistema      - a raiz do BoLinux, protegida (só navegação);
 *   Usuário      - /usuario, os arquivos pessoais (fora dos pacotes);
 *   Atualizações - /cache, os pacotes baixados pelo bop, com exclusão.
 *
 * O módulo desenha dentro da janela (janela.c) e recebe teclado e mouse
 * do sergra. Toda área corresponde a um diretório real do sistema.
 */
#ifndef BOLINUX_ARQUIVOS_H
#define BOLINUX_ARQUIVOS_H

#include "janela.h"

/* Teclas simbólicas entregues pelo sergra. */
enum {
    ARQ_TECLA_NENHUMA = 0,
    ARQ_TECLA_CIMA,
    ARQ_TECLA_BAIXO,
    ARQ_TECLA_ESQUERDA,
    ARQ_TECLA_DIREITA,
    ARQ_TECLA_ENTER,
    ARQ_TECLA_ESCAPE,
    ARQ_TECLA_BACKSPACE,
    ARQ_TECLA_TAB,
    ARQ_TECLA_PAGEUP,
    ARQ_TECLA_PAGEDOWN,
    ARQ_TECLA_HOME,
    ARQ_TECLA_END,
    ARQ_TECLA_DELETE
};

typedef struct Arquivos Arquivos;

/* Cria o gerenciador (janela centralizada, área Usuário aberta). */
Arquivos *arquivos_criar(void);

/* Libera o gerenciador e o que ele mantém. */
void arquivos_destruir(Arquivos *arquivos);

/* Janela do gerenciador (para o sergra desenhar e posicionar). */
Janela *arquivos_janela(Arquivos *arquivos);

/* Processa eventos dentro da janela. */
void arquivos_tecla(Arquivos *arquivos, int tecla);
void arquivos_caractere(Arquivos *arquivos, char caractere);
int arquivos_rolar(Arquivos *arquivos, int dentes);

/* O conteúdo mudou desde a última consulta? (zera o aviso) */
int arquivos_alterou(Arquivos *arquivos);

/* O X da janela foi apertado: o sergra fecha a janela. */
int arquivos_deve_fechar(Arquivos *arquivos);

/* A janela mudou de tamanho: reajusta a lista visível. */
void arquivos_redimensionar(Arquivos *arquivos);

#endif /* BOLINUX_ARQUIVOS_H */
