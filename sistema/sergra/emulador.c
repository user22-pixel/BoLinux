/* BoLinux - emulador: tela de texto da janela do sergra.
 *
 * Interpreta a saída do programa que roda dentro da janela como um
 * terminal simples: decodifica o texto UTF-8, guarda os caracteres em
 * uma grade com histórico e entende as sequências de controle mais
 * comuns (quebra de linha, retorno, apagamento e posicionamento do
 * cursor).
 */
#include <string.h>

#include "emulador.h"

/* Estados da montagem de uma sequência de escape. */
enum {
    ESTADO_NORMAL = 0,
    ESTADO_ESC,
    ESTADO_CSI
};

void emu_iniciar(Emulador *emu, int colunas, int linhas)
{
    memset(emu, 0, sizeof *emu);
    emu_redimensionar(emu, colunas, linhas);
    emu->seguir = 1;
}

static int limitar(int valor, int minimo, int maximo)
{
    if (valor < minimo)
        return minimo;
    if (valor > maximo)
        return maximo;
    return valor;
}

static void ajustar_topo(Emulador *emu);

void emu_redimensionar(Emulador *emu, int colunas, int linhas)
{
    emu->colunas = limitar(colunas, 1, EMU_COLUNAS_MAX);
    emu->linhas = limitar(linhas, 1, EMU_LINHAS_MAX);
    if (emu->cursor_coluna >= emu->colunas) {
        emu->cursor_coluna = emu->colunas - 1;
        emu->quebra_pendente = 1;
    }
    ajustar_topo(emu);
}

/* Rola o histórico uma linha para cima quando o cursor passa do fim. */
static void rolar(Emulador *emu)
{
    if (emu->cursor_linha < EMU_LINHAS_MAX)
        return;

    memmove(emu->celulas[0], emu->celulas[1],
            sizeof emu->celulas[0] * (EMU_LINHAS_MAX - 1));
    memset(emu->celulas[EMU_LINHAS_MAX - 1], 0,
           sizeof emu->celulas[EMU_LINHAS_MAX - 1]);

    emu->cursor_linha = EMU_LINHAS_MAX - 1;
    if (emu->topo > 0)
        emu->topo--;
}

/* Mantém a área visível válida: acompanha a saída no modo normal e
 * respeita a rolagem manual quando o usuário subiu pelo histórico. */
static void ajustar_topo(Emulador *emu)
{
    int maximo = emu->cursor_linha - emu->linhas + 1;

    if (maximo < 0)
        maximo = 0;
    if (maximo > EMU_LINHAS_MAX - emu->linhas)
        maximo = EMU_LINHAS_MAX - emu->linhas;

    if (emu->seguir)
        emu->topo = maximo;
    if (emu->topo > maximo)
        emu->topo = maximo;
    if (emu->topo < 0)
        emu->topo = 0;
}

static void limpar_linha(Emulador *emu, int linha)
{
    if (linha < 0 || linha >= EMU_LINHAS_MAX)
        return;
    memset(emu->celulas[linha], 0, sizeof emu->celulas[linha]);
}

static void avancar_cursor(Emulador *emu)
{
    if (emu->cursor_coluna + 1 >= emu->colunas) {
        /* Chegou à última coluna: a quebra fica pendente até o próximo
         * caractere, como nos terminais de verdade. */
        emu->quebra_pendente = 1;
        return;
    }
    emu->cursor_coluna++;
}

/* Aplica a quebra pendente (ou um cursor fora da largura) antes de
 * escrever um caractere. */
static void quebrar_se_preciso(Emulador *emu)
{
    if (!emu->quebra_pendente && emu->cursor_coluna < emu->colunas)
        return;
    emu->quebra_pendente = 0;
    emu->cursor_coluna = 0;
    emu->cursor_linha++;
    rolar(emu);
}

/* Escreve um code point na tela (controles e caracteres comuns). */
static void escrever_caractere(Emulador *emu, uint32_t c)
{
    if (emu->cursor_linha < 0)
        emu->cursor_linha = 0;

    switch (c) {
    case '\n':
        emu->quebra_pendente = 0;
        emu->cursor_linha++;
        rolar(emu);
        break;
    case '\r':
        emu->quebra_pendente = 0;
        emu->cursor_coluna = 0;
        break;
    case '\b':
        emu->quebra_pendente = 0;
        if (emu->cursor_coluna > 0)
            emu->cursor_coluna--;
        break;
    case '\t':
        do {
            quebrar_se_preciso(emu);
            emu->celulas[emu->cursor_linha][emu->cursor_coluna] = ' ';
            avancar_cursor(emu);
        } while (emu->cursor_coluna % 8 != 0);
        break;
    case 7: /* campainha: sem som */
        break;
    default:
        if (c < 32)
            break;
        quebrar_se_preciso(emu);
        emu->celulas[emu->cursor_linha][emu->cursor_coluna] = c;
        avancar_cursor(emu);
        break;
    }
}

static int parametro(const Emulador *emu, int indice, int padrao)
{
    if (indice >= emu->total_parametros || emu->parametros[indice] == 0)
        return padrao;
    return emu->parametros[indice];
}

static void executar_csi(Emulador *emu, char comando)
{
    int primeiro = parametro(emu, 0, 1);
    int segundo = parametro(emu, 1, 1);

    switch (comando) {
    case 'H':
    case 'f':
        emu->quebra_pendente = 0;
        emu->cursor_linha = limitar(primeiro - 1, 0, EMU_LINHAS_MAX - 1);
        emu->cursor_coluna = limitar(segundo - 1, 0, EMU_COLUNAS_MAX - 1);
        break;
    case 'A':
        emu->quebra_pendente = 0;
        emu->cursor_linha = limitar(emu->cursor_linha - primeiro, 0,
                                    EMU_LINHAS_MAX - 1);
        break;
    case 'B':
        emu->quebra_pendente = 0;
        emu->cursor_linha = limitar(emu->cursor_linha + primeiro, 0,
                                    EMU_LINHAS_MAX - 1);
        break;
    case 'C':
        emu->quebra_pendente = 0;
        emu->cursor_coluna = limitar(emu->cursor_coluna + primeiro, 0,
                                     EMU_COLUNAS_MAX - 1);
        break;
    case 'D':
        emu->quebra_pendente = 0;
        emu->cursor_coluna = limitar(emu->cursor_coluna - primeiro, 0,
                                     EMU_COLUNAS_MAX - 1);
        break;
    case 'J':
        /* ED: sem parâmetro vale 0 (do cursor até o fim da tela). */
        switch (parametro(emu, 0, 0)) {
        case 2:
            for (int i = 0; i < EMU_LINHAS_MAX; i++)
                limpar_linha(emu, i);
            emu->cursor_linha = 0;
            emu->cursor_coluna = 0;
            emu->topo = 0;
            break;
        case 0:
            for (int c = emu->cursor_coluna; c < EMU_COLUNAS_MAX; c++)
                emu->celulas[emu->cursor_linha][c] = 0;
            for (int l = emu->cursor_linha + 1; l < EMU_LINHAS_MAX; l++)
                limpar_linha(emu, l);
            break;
        }
        break;
    case 'K':
        /* EL: sem parâmetro vale 0 (do cursor até o fim da linha). */
        switch (parametro(emu, 0, 0)) {
        case 0:
            for (int c = emu->cursor_coluna; c < EMU_COLUNAS_MAX; c++)
                emu->celulas[emu->cursor_linha][c] = 0;
            break;
        case 1:
            for (int c = 0; c <= emu->cursor_coluna && c < EMU_COLUNAS_MAX; c++)
                emu->celulas[emu->cursor_linha][c] = 0;
            break;
        case 2:
            limpar_linha(emu, emu->cursor_linha);
            break;
        }
        break;
    default:
        /* m (cores), h/l (modos) e demais: ignorados nesta versão. */
        break;
    }
}

static void processar_code_point(Emulador *emu, uint32_t c)
{
    switch (emu->estado) {
    case ESTADO_NORMAL:
        if (c == 27)
            emu->estado = ESTADO_ESC;
        else
            escrever_caractere(emu, c);
        break;

    case ESTADO_ESC:
        if (c == '[') {
            emu->estado = ESTADO_CSI;
            emu->total_parametros = 0;
            emu->parametro_atual = 0;
            emu->tem_parametro = 0;
        } else {
            emu->estado = ESTADO_NORMAL;
        }
        break;

    case ESTADO_CSI:
        if (c >= '0' && c <= '9') {
            emu->parametro_atual = emu->parametro_atual * 10 + (int)(c - '0');
            emu->tem_parametro = 1;
        } else if (c == ';') {
            if (emu->total_parametros < 4)
                emu->parametros[emu->total_parametros++] =
                    emu->parametro_atual;
            emu->parametro_atual = 0;
            emu->tem_parametro = 0;
        } else {
            if (emu->tem_parametro || emu->total_parametros > 0) {
                if (emu->total_parametros < 4)
                    emu->parametros[emu->total_parametros++] =
                        emu->parametro_atual;
            }
            executar_csi(emu, (char)c);
            emu->estado = ESTADO_NORMAL;
            emu->total_parametros = 0;
            emu->parametro_atual = 0;
            emu->tem_parametro = 0;
        }
        break;

    default:
        emu->estado = ESTADO_NORMAL;
        break;
    }
}

/* Tenta decodificar um caractere UTF-8 do início do buffer.
 * Retorna 1 quando um code point saiu (com quantos bytes consumiu)
 * e 0 quando faltam bytes. Sequências inválidas viram o byte cru. */
static int decodificar_utf8(const unsigned char *bytes, int total,
                            uint32_t *saida, int *consumidos)
{
    if (total <= 0)
        return 0;

    unsigned char primeiro = bytes[0];
    int esperados;
    uint32_t c;

    if (primeiro < 0x80) {
        esperados = 1;
        c = primeiro;
    } else if ((primeiro & 0xE0) == 0xC0) {
        esperados = 2;
        c = primeiro & 0x1F;
    } else if ((primeiro & 0xF0) == 0xE0) {
        esperados = 3;
        c = primeiro & 0x0F;
    } else if ((primeiro & 0xF8) == 0xF0) {
        esperados = 4;
        c = primeiro & 0x07;
    } else {
        *saida = primeiro;
        *consumidos = 1;
        return 1;
    }

    if (total < esperados)
        return 0;

    for (int i = 1; i < esperados; i++) {
        if ((bytes[i] & 0xC0) != 0x80) {
            /* Sequência quebrada: mostra o primeiro byte como veio. */
            *saida = primeiro;
            *consumidos = 1;
            return 1;
        }
        c = (c << 6) | (bytes[i] & 0x3F);
    }

    *saida = c;
    *consumidos = esperados;
    return 1;
}

void emu_escrever(Emulador *emu, const char *dados, int quantidade)
{
    for (int i = 0; i < quantidade; i++) {
        if (emu->total_pendente >= (int)sizeof emu->pendente) {
            /* Buffer cheio sem sequência válida: descarrega o primeiro. */
            processar_code_point(emu, emu->pendente[0]);
            memmove(emu->pendente, emu->pendente + 1,
                    --emu->total_pendente);
        }

        emu->pendente[emu->total_pendente++] = (unsigned char)dados[i];

        uint32_t c;
        int consumidos;
        while (decodificar_utf8(emu->pendente, emu->total_pendente,
                                &c, &consumidos)) {
            processar_code_point(emu, c);
            memmove(emu->pendente, emu->pendente + consumidos,
                    emu->total_pendente - consumidos);
            emu->total_pendente -= consumidos;
        }
    }

    ajustar_topo(emu);
}

uint32_t emu_caractere(const Emulador *emu, int linha, int coluna)
{
    int alvo = emu->topo + linha;

    if (alvo < 0 || alvo >= EMU_LINHAS_MAX ||
        coluna < 0 || coluna >= EMU_COLUNAS_MAX)
        return ' ';

    uint32_t c = emu->celulas[alvo][coluna];
    return c == 0 ? ' ' : c;
}

int emu_cursor_linha(const Emulador *emu)
{
    int visivel = emu->cursor_linha - emu->topo;
    return (visivel >= 0 && visivel < emu->linhas) ? visivel : -1;
}

int emu_cursor_coluna(const Emulador *emu)
{
    if (emu_cursor_linha(emu) < 0 || emu->cursor_coluna >= emu->colunas)
        return -1;
    return emu->cursor_coluna;
}

int emu_rolar(Emulador *emu, int linhas)
{
    int anterior = emu->topo;
    int maximo = emu->cursor_linha - emu->linhas + 1;

    if (maximo < 0)
        maximo = 0;
    if (maximo > EMU_LINHAS_MAX - emu->linhas)
        maximo = EMU_LINHAS_MAX - emu->linhas;

    emu->topo += linhas;
    if (emu->topo > maximo)
        emu->topo = maximo;
    if (emu->topo < 0)
        emu->topo = 0;

    /* No fim do histórico, volta a acompanhar a saída. */
    emu->seguir = emu->topo >= maximo;

    return emu->topo != anterior;
}

int emu_topo(const Emulador *emu)
{
    return emu->topo;
}

int emu_total(const Emulador *emu)
{
    return emu->cursor_linha + 1;
}
