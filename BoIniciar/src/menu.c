/* BoIniciar - menu de inicialização com a aparência do menu clássico do
 * SYSLINUX (menu.c32): caixa azul, título em ciano, entradas em branco,
 * barra de seleção branca.
 *
 * A implementação é própria: apenas a aparência e o comportamento do menu
 * original são reproduzidos.
 */
#include "boiniciar.h"
#include "menu.h"
#include "tela.h"
#include "log.h"

#define MARGEM          10
#define LINHAS_MENU     12
#define CAIXA_X         MARGEM
#define CAIXA_Y         0
#define CAIXA_LARGURA   (TELA_LARGURA - 2 * MARGEM) /* 60 colunas */
#define CAIXA_ALTURA    (3 + LINHAS_MENU + 1)       /* borda + título + linhas */

/* Cores do menu clássico (equivalentes ao padrão do menu.c32). */
#define COR_TELA     ATTR(COR_CINZA_CLARO, COR_PRETO)
#define COR_BORDA    ATTR(COR_PRETO, COR_AZUL)
#define COR_TITULO   ATTR(COR_CIANO_CLARO, COR_AZUL)
#define COR_NORMAL   ATTR(COR_BRANCO, COR_AZUL)
#define COR_DESATIVA ATTR(COR_CINZA_ESCURO, COR_AZUL)
#define COR_SELECAO  ATTR(COR_PRETO, COR_CINZA_CLARO)
#define COR_AVISO    ATTR(COR_CINZA_CLARO, COR_PRETO)
#define COR_CONTAGEM ATTR(COR_BRANCO, COR_PRETO)

/* Glifos de moldura no padrão CP437. */
#define GLIFO_CANTO_SUP_ESQ  '\xDA'
#define GLIFO_CANTO_SUP_DIR  '\xBF'
#define GLIFO_CANTO_INF_ESQ  '\xC0'
#define GLIFO_CANTO_INF_DIR  '\xD9'
#define GLIFO_HORIZONTAL     '\xC4'
#define GLIFO_VERTICAL       '\xB3'
#define GLIFO_TE_ESQ         '\xC3'
#define GLIFO_TE_DIR         '\xB4'

static void desenhar_borda_horizontal(int y, char esquerda, char direita)
{
    int x;

    tela_celula(CAIXA_X, y, esquerda, COR_BORDA);
    for (x = 1; x < CAIXA_LARGURA - 1; x++)
        tela_celula(CAIXA_X + x, y, GLIFO_HORIZONTAL, COR_BORDA);
    tela_celula(CAIXA_X + CAIXA_LARGURA - 1, y, direita, COR_BORDA);
}

/* Desenha uma linha de entrada do menu. `entrada` NULL desenha linha vazia. */
static void desenhar_linha(int linha, const entrada_menu *entrada,
                           int selecionada)
{
    uint8_t atributo;
    char texto[57];
    int i;

    if (entrada == NULL) {
        atributo = selecionada ? COR_SELECAO : COR_NORMAL;
        tela_preencher(CAIXA_X + 1, linha, 58, 1, ' ', atributo);
    } else {
        if (selecionada)
            atributo = COR_SELECAO;
        else if (entrada->desativada)
            atributo = COR_DESATIVA;
        else
            atributo = COR_NORMAL;

        for (i = 0; i < 56; i++)
            texto[i] = ' ';
        texto[56] = '\0';
        for (i = 0; i < 56 && entrada->rotulo[i] != '\0'; i++)
            texto[i] = entrada->rotulo[i];

        tela_texto(CAIXA_X + 1, linha, texto, atributo);
        tela_celula(CAIXA_X + 1 + 56, linha, ' ', atributo);
        tela_celula(CAIXA_X + 1 + 57, linha, ' ', atributo);
    }
    tela_celula(CAIXA_X, linha, GLIFO_VERTICAL, COR_BORDA);
    tela_celula(CAIXA_X + CAIXA_LARGURA - 1, linha, GLIFO_VERTICAL, COR_BORDA);
}

static void desenhar_menu(const configuracao_menu *config,
                          const int *visiveis, int n_visiveis, int selecionada)
{
    int i;
    int titulo_tamanho = (int)strlen(config->titulo);
    int titulo_x = CAIXA_X + 1 + (CAIXA_LARGURA - 2 - titulo_tamanho) / 2;

    tela_limpar(COR_TELA);

    /* Linha superior, título e separador. */
    desenhar_borda_horizontal(CAIXA_Y, GLIFO_CANTO_SUP_ESQ,
                              GLIFO_CANTO_SUP_DIR);

    tela_celula(CAIXA_X, CAIXA_Y + 1, GLIFO_VERTICAL, COR_BORDA);
    tela_preencher(CAIXA_X + 1, CAIXA_Y + 1, CAIXA_LARGURA - 2, 1, ' ',
                   COR_TITULO);
    tela_texto(titulo_x, CAIXA_Y + 1, config->titulo, COR_TITULO);
    tela_celula(CAIXA_X + CAIXA_LARGURA - 1, CAIXA_Y + 1, GLIFO_VERTICAL,
                COR_BORDA);

    desenhar_borda_horizontal(CAIXA_Y + 2, GLIFO_TE_ESQ, GLIFO_TE_DIR);

    /* Entradas visíveis. */
    for (i = 0; i < LINHAS_MENU; i++) {
        const entrada_menu *entrada = NULL;
        int selecionada_linha = 0;

        if (i < n_visiveis) {
            entrada = &config->entradas[visiveis[i]];
            selecionada_linha = (i == selecionada);
        }
        desenhar_linha(CAIXA_Y + 3 + i, entrada, selecionada_linha);
    }

    desenhar_borda_horizontal(CAIXA_Y + CAIXA_ALTURA - 1,
                              GLIFO_CANTO_INF_ESQ, GLIFO_CANTO_INF_DIR);
}

/* Contagem regressiva visível: se o número parar de mudar, o laço do menu
 * travou (e não é só o carregamento do kernel demorando). */
static void desenhar_contagem(int segundos)
{
    char texto[48];

    snprintf(texto, sizeof texto, "Iniciando em %d s...", segundos);
    tela_preencher(0, TELA_ALTURA - 1, TELA_LARGURA, 1, ' ', COR_CONTAGEM);
    tela_texto(2, TELA_ALTURA - 1, texto, COR_CONTAGEM);
}

const entrada_menu *menu_executar(const configuracao_menu *config)
{
    int visiveis[MENU_MAX_ENTRADAS];
    int n_visiveis = 0;
    int selecionada = 0;
    int restante;
    int redesenhar = 1;
    int i;

    for (i = 0; i < config->quantidade && i < MENU_MAX_ENTRADAS; i++)
        if (!config->entradas[i].oculta)
            visiveis[n_visiveis++] = i;

    if (!config->mostrar_menu)
        return &config->entradas[config->entrada_padrao];

    restante = config->tempo * 10;
    log_escrever("menu: aberto");

    for (;;) {
        tecla t = TECLA_NENHUMA;
        int tem_tecla;

        if (redesenhar) {
            desenhar_menu(config, visiveis, n_visiveis, selecionada);
            redesenhar = 0;
        }

        tela_atualizar();

        /* No primeiro ciclo, registra cada etapa no log: se o boot travar,
         * a última linha mostra onde foi. */
        if (restante == config->tempo * 10)
            log_escrever("menu: esperando");
        tela_esperar(100);
        if (restante == config->tempo * 10)
            log_escrever("menu: lendo tecla");

        tem_tecla = tela_ler_tecla(&t);

        if (restante > 0) {
            if (restante % 10 == 0) {
                char aviso[48];

                snprintf(aviso, sizeof aviso, "menu: restante %d", restante / 10);
                log_escrever(aviso);
                desenhar_contagem(restante / 10);
            }
            restante--;
            if (restante == 0 && config->tempo > 0) {
                log_escrever("menu: contagem concluida");
                return &config->entradas[config->entrada_padrao];
            }
        }

        if (!tem_tecla)
            continue;

        switch (t) {
        case TECLA_CIMA:
        case TECLA_ESQUERDA:
            for (i = selecionada - 1; i >= 0; i--)
                if (!config->entradas[visiveis[i]].desativada) {
                    selecionada = i;
                    redesenhar = 1;
                    break;
                }
            break;
        case TECLA_BAIXO:
        case TECLA_DIREITA:
            for (i = selecionada + 1; i < n_visiveis; i++)
                if (!config->entradas[visiveis[i]].desativada) {
                    selecionada = i;
                    redesenhar = 1;
                    break;
                }
            break;
        case TECLA_HOME:
        case TECLA_PG_CIMA:
            selecionada = 0;
            redesenhar = 1;
            break;
        case TECLA_FIM:
        case TECLA_PG_BAIXO:
            selecionada = n_visiveis > 0 ? n_visiveis - 1 : 0;
            redesenhar = 1;
            break;
        case TECLA_ENTER:
            if (n_visiveis > 0 &&
                !config->entradas[visiveis[selecionada]].desativada)
                return &config->entradas[visiveis[selecionada]];
            break;
        default:
            /* Esc e demais teclas são ignorados (NOESCAPE). */
            break;
        }
    }
}
