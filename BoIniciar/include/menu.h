/* BoIniciar - menu de inicialização no estilo clássico do SYSLINUX. */
#ifndef BOINICIAR_MENU_H
#define BOINICIAR_MENU_H

#define MENU_MAX_ENTRADAS 8
#define MENU_TAM_TEXTO    256

typedef struct {
    char rotulo[MENU_TAM_TEXTO];
    char kernel[MENU_TAM_TEXTO];   /* caminho do kernel no UltraFS */
    char linha[MENU_TAM_TEXTO * 2]; /* parâmetros passados ao kernel */
    int  oculta;                  /* não aparece no menu */
    int  desativada;              /* aparece, mas não pode ser iniciada */
} entrada_menu;

typedef struct {
    char titulo[MENU_TAM_TEXTO];
    int  tempo;                   /* segundos de contagem; 0 = sem contagem */
    int  entrada_padrao;          /* índice iniciado ao fim da contagem */
    int  mostrar_menu;            /* 0 = inicia direto a entrada padrão */
    int  modo_tela;               /* TELA_AUTO, TELA_TEXTO ou TELA_GRAFICO */
    int  quantidade;
    entrada_menu entradas[MENU_MAX_ENTRADAS];
} configuracao_menu;

/* Desenha o menu e devolve a entrada escolhida (nunca NULL em uso normal). */
const entrada_menu *menu_executar(const configuracao_menu *config);

#endif
