/* BoIniciar - tela de texto 80x25 sobre UEFI.
 *
 * Duas formas de apresentação, escolhidas automaticamente:
 *  - GOP (gráfico): a fonte 8x16 do console é desenhada no framebuffer,
 *    com paleta VGA fiel ao console de texto clássico;
 *  - serial (texto): a mesma grade vira sequências ANSI na COM1, usada
 *    quando o firmware não oferece saída gráfica.
 *
 * O teclado vem do protocolo de entrada de texto do firmware e, também,
 * da serial (setas ANSI, Enter e Esc).
 */
#include "boiniciar.h"
#include "tela.h"
#include "serial.h"
#include "fonte.h"

#define CELULA_LARGURA 8
#define CELULA_ALTURA  16

typedef struct {
    char    caractere;
    uint8_t atributo;
} celula;

static celula grade[TELA_ALTURA][TELA_LARGURA];
static celula grade_anterior[TELA_ALTURA][TELA_LARGURA];
static int sujo = 1;

/* Saída gráfica */
static EFI_GRAPHICS_OUTPUT_PROTOCOL *gop;
static EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *gop_info;
static uint8_t *framebuffer;
static unsigned escala = 1;
static unsigned deslocamento_x;
static unsigned deslocamento_y;

/* Paleta VGA clássica (0xRRGGBB). */
static const uint32_t paleta[16] = {
    0x000000, 0x0000AA, 0x00AA00, 0x00AAAA,
    0xAA0000, 0xAA00AA, 0xAA5500, 0xAAAAAA,
    0x555555, 0x5555FF, 0x55FF55, 0x55FFFF,
    0xFF5555, 0xFF55FF, 0xFFFF55, 0xFFFFFF
};

/* Estado da entrada serial (sequências de escape ANSI). */
static unsigned char serial_pendente[8];
static int serial_pendentes;
static int serial_esc;
static int serial_colchete;

/* -------------------------------------------------------------------------
 * Inicialização
 * ------------------------------------------------------------------------- */
void tela_iniciar(int modo)
{
    void *interface = NULL;

    sujo = 1;
    gop = NULL;
    gop_info = NULL;
    framebuffer = NULL;
    escala = 1;
    deslocamento_x = 0;
    deslocamento_y = 0;
    tela_cursor(0);

    if (modo != TELA_TEXTO &&
        efi_sucesso(efi_st->BootServices->LocateProtocol(
            (EFI_GUID *)&efi_guid_gop, NULL, &interface)) && interface) {
        gop = interface;
        gop_info = gop->Mode->Informacao;

        if (gop_info != NULL && gop_info->ResolucaoHorizontal > 0 &&
            gop_info->ResolucaoVertical > 0) {
            framebuffer = (uint8_t *)(uintptr_t)gop->Mode->BaseFrameBuffer;

            escala = (unsigned)(gop_info->ResolucaoHorizontal /
                                (TELA_LARGURA * CELULA_LARGURA));
            if (gop_info->ResolucaoVertical / (TELA_ALTURA * CELULA_ALTURA) <
                escala)
                escala = (unsigned)(gop_info->ResolucaoVertical /
                                    (TELA_ALTURA * CELULA_ALTURA));
            if (escala == 0)
                escala = 1;

            deslocamento_x = (unsigned)((gop_info->ResolucaoHorizontal -
                                         TELA_LARGURA * CELULA_LARGURA * escala) / 2);
            deslocamento_y = (unsigned)((gop_info->ResolucaoVertical -
                                         TELA_ALTURA * CELULA_ALTURA * escala) / 2);
        }
    }

    tela_limpar(ATTR(COR_CINZA_CLARO, COR_PRETO));
}

int tela_grafica(void)
{
    return framebuffer != NULL;
}

void tela_cursor(int visivel)
{
    if (efi_st->ConOut != NULL)
        efi_st->ConOut->EnableCursor(efi_st->ConOut, visivel ? TRUE : FALSE);
}

/* -------------------------------------------------------------------------
 * Grade
 * ------------------------------------------------------------------------- */
void tela_limpar(uint8_t atributo)
{
    int x, y;

    for (y = 0; y < TELA_ALTURA; y++)
        for (x = 0; x < TELA_LARGURA; x++) {
            grade[y][x].caractere = ' ';
            grade[y][x].atributo = atributo;
        }
    sujo = 1;
}

void tela_celula(int x, int y, char caractere, uint8_t atributo)
{
    if (x < 0 || x >= TELA_LARGURA || y < 0 || y >= TELA_ALTURA)
        return;
    grade[y][x].caractere = caractere;
    grade[y][x].atributo = atributo;
    sujo = 1;
}

void tela_texto(int x, int y, const char *texto, uint8_t atributo)
{
    while (*texto != '\0' && x < TELA_LARGURA) {
        tela_celula(x, y, *texto, atributo);
        x++;
        texto++;
    }
}

void tela_preencher(int x, int y, int largura, int altura, char caractere,
                    uint8_t atributo)
{
    int i, j;

    for (j = 0; j < altura; j++)
        for (i = 0; i < largura; i++)
            tela_celula(x + i, y + j, caractere, atributo);
}

/* -------------------------------------------------------------------------
 * Apresentação gráfica (GOP)
 * ------------------------------------------------------------------------- */
static int contar_bits(uint32_t valor)
{
    int n = 0;

    while (valor != 0) {
        n += (int)(valor & 1u);
        valor >>= 1;
    }
    return n;
}

static int bits_baixos(uint32_t valor)
{
    int n = 0;

    if (valor == 0)
        return 0;
    while ((valor & 1u) == 0) {
        valor >>= 1;
        n++;
    }
    return n;
}

static void pixel(unsigned x, unsigned y, uint32_t rgb)
{
    uint8_t *p;
    uint8_t r = (uint8_t)(rgb >> 16);
    uint8_t g = (uint8_t)(rgb >> 8);
    uint8_t b = (uint8_t)rgb;

    if (x >= gop_info->ResolucaoHorizontal || y >= gop_info->ResolucaoVertical)
        return;

    p = framebuffer + (uint64_t)y * gop_info->PixelsPorLinha * 4 + (uint64_t)x * 4;

    switch (gop_info->FormatoPixel) {
    case PixelRedGreenBlueReserved8BitPerColor:
        p[0] = r; p[1] = g; p[2] = b; p[3] = 0;
        break;
    case PixelBlueGreenRedReserved8BitPerColor:
        p[0] = b; p[1] = g; p[2] = r; p[3] = 0;
        break;
    case PixelBitMask: {
        uint32_t valor = 0;
        struct { uint32_t mascara; uint8_t canal; } canais[3] = {
            { gop_info->InformacaoPixel.MascaraVermelho, r },
            { gop_info->InformacaoPixel.MascaraVerde,    g },
            { gop_info->InformacaoPixel.MascaraAzul,     b },
        };
        int i;
        for (i = 0; i < 3; i++) {
            uint32_t mascara = canais[i].mascara;
            int bits, deslocamento;
            uint32_t v;
            if (mascara == 0)
                continue;
            bits = contar_bits(mascara);
            deslocamento = bits_baixos(mascara);
            v = (uint32_t)((uint64_t)canais[i].canal * ((1u << bits) - 1) / 255);
            valor |= (v << deslocamento) & mascara;
        }
        *(uint32_t *)p = valor;
        break;
    }
    default:
        break;
    }
}

static void desenhar_celula_grafica(int coluna, int linha, const celula *c)
{
    uint8_t fg = c->atributo & 0x0F;
    uint8_t bg = (c->atributo >> 4) & 0x07;
    uint32_t cor_frente = paleta[fg];
    uint32_t cor_fundo = paleta[bg];
    const uint8_t *glifo = &fonte_8x16[(unsigned char)c->caractere * 16];
    unsigned base_x = deslocamento_x + (unsigned)coluna * CELULA_LARGURA * escala;
    unsigned base_y = deslocamento_y + (unsigned)linha * CELULA_ALTURA * escala;
    unsigned gx, gy, ex, ey;

    for (gy = 0; gy < CELULA_ALTURA; gy++) {
        uint8_t bits = glifo[gy];
        for (gx = 0; gx < CELULA_LARGURA; gx++) {
            uint32_t cor = (bits & (0x80 >> gx)) ? cor_frente : cor_fundo;
            for (ey = 0; ey < escala; ey++)
                for (ex = 0; ex < escala; ex++)
                    pixel(base_x + gx * escala + ex, base_y + gy * escala + ey, cor);
        }
    }
}

static void apresentar_grafico(void)
{
    int x, y;

    for (y = 0; y < TELA_ALTURA; y++)
        for (x = 0; x < TELA_LARGURA; x++)
            if (sujo ||
                grade[y][x].caractere != grade_anterior[y][x].caractere ||
                grade[y][x].atributo != grade_anterior[y][x].atributo)
                desenhar_celula_grafica(x, y, &grade[y][x]);

    efi_copiar_memoria(grade_anterior, grade, sizeof grade);
}

/* -------------------------------------------------------------------------
 * Apresentação em texto (serial com ANSI)
 * ------------------------------------------------------------------------- */
static const char *utf8_cp437(unsigned char c)
{
    switch (c) {
    case 0xB3: return "\xE2\x94\x82"; /* │ */
    case 0xC4: return "\xE2\x94\x80"; /* ─ */
    case 0xDA: return "\xE2\x94\x8C"; /* ┌ */
    case 0xBF: return "\xE2\x94\x90"; /* ┐ */
    case 0xC0: return "\xE2\x94\x94"; /* └ */
    case 0xD9: return "\xE2\x94\x98"; /* ┘ */
    case 0xC3: return "\xE2\x94\x9C"; /* ├ */
    case 0xB4: return "\xE2\x94\xA4"; /* ┤ */
    default:   return NULL;
    }
}

static void ansi_cor(uint8_t atributo)
{
    /* Ordem VGA: preto, azul, verde, ciano, vermelho, magenta, marrom, cinza.
     * Ordem ANSI: preto, vermelho, verde, amarelo, azul, magenta, ciano, branco. */
    static const int ansi_fg[16] = {
        30, 34, 32, 36, 31, 35, 33, 37,
        90, 94, 92, 96, 91, 95, 93, 97
    };
    static const int ansi_bg[8] = { 40, 44, 42, 46, 41, 45, 43, 47 };
    int frente = atributo & 0x0F;
    int fundo = (atributo >> 4) & 0x07;
    char buffer[32];

    snprintf(buffer, sizeof buffer, "\033[%d;%dm", ansi_fg[frente],
             ansi_bg[fundo]);
    serial_imprimir(buffer);
}

static void serial_celula(const celula *c)
{
    const char *substituto;
    unsigned char ch = (unsigned char)c->caractere;

    if (ch >= 0x20 && ch < 0x7F) {
        serial_escrever((char)ch);
    } else if ((substituto = utf8_cp437(ch)) != NULL) {
        serial_imprimir(substituto);
    } else {
        serial_escrever(' ');
    }
}

static void apresentar_texto(void)
{
    int x, y;
    uint8_t atributo_atual = 0xFF;

    /* Cursor em casa e sem piscar. */
    serial_imprimir("\033[?25l\033[H");

    for (y = 0; y < TELA_ALTURA; y++) {
        for (x = 0; x < TELA_LARGURA; x++) {
            if (grade[y][x].atributo != atributo_atual) {
                atributo_atual = grade[y][x].atributo;
                ansi_cor(atributo_atual);
            }
            serial_celula(&grade[y][x]);
        }
        serial_imprimir("\033[0m\n");
        atributo_atual = 0xFF;
    }
    serial_imprimir("\033[0m");
}

void tela_atualizar(void)
{
    if (!sujo)
        return;

    if (tela_grafica())
        apresentar_grafico();
    else
        apresentar_texto();
    sujo = 0;
}

/* -------------------------------------------------------------------------
 * Tempo e teclado
 * ------------------------------------------------------------------------- */
void tela_esperar(int milissegundos)
{
    efi_st->BootServices->Stall((UINTN)milissegundos * 1000);
}

static tecla traduzir_efi(EFI_INPUT_KEY *t)
{
    switch (t->ScanCode) {
    case 0x01: return TECLA_CIMA;
    case 0x02: return TECLA_BAIXO;
    case 0x03: return TECLA_DIREITA;
    case 0x04: return TECLA_ESQUERDA;
    case 0x05: return TECLA_PG_CIMA;
    case 0x06: return TECLA_PG_BAIXO;
    case 0x07: return TECLA_HOME;
    case 0x08: return TECLA_FIM;
    default: break;
    }
    if (t->UnicodeChar == 0x0D || t->UnicodeChar == 0x0A)
        return TECLA_ENTER;
    if (t->UnicodeChar == 0x1B)
        return TECLA_ESC;
    if (t->UnicodeChar >= 0x20)
        return TECLA_OUTRA;
    return TECLA_NENHUMA;
}

static int ler_tecla_efi(tecla *saida)
{
    EFI_INPUT_KEY t;

    if (efi_st->ConIn == NULL)
        return 0;

    /* Só lê quando o firmware avisa que há tecla: alguns firmwares reais
     * bloqueiam dentro do ReadKeyStroke quando não há nada digitado. */
    if (efi_st->ConIn->WaitForKey != NULL &&
        !efi_sucesso(efi_st->BootServices->CheckEvent(
            efi_st->ConIn->WaitForKey)))
        return 0;

    if (!efi_sucesso(efi_st->ConIn->ReadKeyStroke(efi_st->ConIn, &t)))
        return 0;

    *saida = traduzir_efi(&t);
    return *saida != TECLA_NENHUMA;
}

static void serial_processar(unsigned char c, tecla *saida, int *achou)
{
    if (serial_esc) {
        if (!serial_colchete) {
            if (c == '[') {
                serial_colchete = 1;
            } else {
                serial_esc = 0;
                *saida = TECLA_ESC;
                *achou = 1;
            }
            return;
        }

        serial_esc = serial_colchete = 0;
        switch (c) {
        case 'A': *saida = TECLA_CIMA;    *achou = 1; break;
        case 'B': *saida = TECLA_BAIXO;   *achou = 1; break;
        case 'C': *saida = TECLA_DIREITA; *achou = 1; break;
        case 'D': *saida = TECLA_ESQUERDA; *achou = 1; break;
        case 'H': *saida = TECLA_HOME;    *achou = 1; break;
        case 'F': *saida = TECLA_FIM;     *achou = 1; break;
        default:
            /* Sequências "ESC [ n ~" (PgUp/PgDn) chegam em duas partes. */
            serial_pendente[serial_pendentes++] = c;
            if (serial_pendentes >= 8)
                serial_pendentes = 0;
            break;
        }
        return;
    }

    if (serial_pendentes > 0) {
        /* Consome o restante de uma sequência iniciada por ESC [ n. */
        unsigned char primeiro = serial_pendente[0];
        serial_pendentes = 0;
        if (c == '~') {
            if (primeiro == '5') { *saida = TECLA_PG_CIMA; *achou = 1; }
            if (primeiro == '6') { *saida = TECLA_PG_BAIXO; *achou = 1; }
        }
        return;
    }

    switch (c) {
    case 0x1B:
        serial_esc = 1;
        serial_colchete = 0;
        break;
    case 0x0D:
        *saida = TECLA_ENTER;
        *achou = 1;
        break;
    case 0x0A:
        *saida = TECLA_ENTER;
        *achou = 1;
        break;
    case 0x7F:
    case 0x08:
        *saida = TECLA_OUTRA;
        *achou = 1;
        break;
    default:
        if (c >= 0x20 && c < 0x7F) {
            *saida = TECLA_OUTRA;
            *achou = 1;
        }
        break;
    }
}

int tela_ler_tecla(tecla *saida)
{
    int c;

    *saida = TECLA_NENHUMA;

    if (ler_tecla_efi(saida))
        return 1;

    /* Limite por chamada: mesmo com uma porta serial que sempre devolve
     * dados, o laço termina (o menu nunca fica preso aqui). */
    {
        int limite = 16;

        while (limite-- > 0 && (c = serial_ler_bruto()) >= 0) {
            int achou = 0;
            tecla t = TECLA_NENHUMA;
            serial_processar((unsigned char)c, &t, &achou);
            if (achou) {
                *saida = t;
                return 1;
            }
        }
    }
    return 0;
}
