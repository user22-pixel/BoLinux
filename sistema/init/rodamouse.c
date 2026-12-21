/* BoLinux - rodamouse: rolagem do console de texto com a roda do mouse.
 *
 * Parte do init (/iniciar), executada em um processo filho em segundo plano.
 * O console de texto do Linux não trata a roda do mouse: o histórico do
 * console só rola com Shift+Page Up/Page Down, processadas pelo kernel.
 * Este auxiliar lê a roda em /dis/input/mice e injeta essas teclas por um
 * teclado virtual (uinput), dando rolagem por mouse também no texto.
 *
 * Quando o sergra está na frente (teclado do console em modo bruto), ele
 * mesmo trata a roda da janela - a injeção é ignorada para não rolar
 * duas vezes.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/uinput.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

#define ARQUIVO_MOUSE   "/dis/input/mice"
#define ARQUIVO_CONSOLE "/dis/tty1"
#define ARQUIVO_UINPUT  "/dis/uinput"

/* Sequência padrão de mouse PS/2 para o modo IMPS/2: pacotes de 4 bytes,
 * com a roda no último. */
static const unsigned char SEQUENCIA_RODA[] = { 0xF3, 200, 0xF3, 100, 0xF3, 80 };

/* Intervalo mínimo entre rolagens: cada Shift+Page Up/Down rola meia tela
 * no console, e um touchpad gera muitos eventos de roda por gesto. */
#define INTERVALO_ROLAGEM_MS 200

static long long agora_ms(void)
{
    struct timespec agora;
    clock_gettime(CLOCK_MONOTONIC, &agora);
    return (long long)agora.tv_sec * 1000 + agora.tv_nsec / 1000000;
}

static int abrir_mouse(void)
{
    int fd = open(ARQUIVO_MOUSE, O_RDWR | O_NONBLOCK);

    if (fd < 0)
        return -1;

    if (write(fd, SEQUENCIA_RODA, sizeof SEQUENCIA_RODA) !=
        (ssize_t)sizeof SEQUENCIA_RODA) {
        close(fd);
        return -1;
    }

    /* O mousedev responde aos comandos PS/2: descarta as respostas. */
    unsigned char resposta[32];
    while (read(fd, resposta, sizeof resposta) > 0)
        ;

    return fd;
}

static int criar_teclado(void)
{
    int fd = open(ARQUIVO_UINPUT, O_WRONLY | O_NONBLOCK);
    if (fd < 0)
        return -1;

    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    ioctl(fd, UI_SET_KEYBIT, KEY_LEFTSHIFT);
    ioctl(fd, UI_SET_KEYBIT, KEY_PAGEUP);
    ioctl(fd, UI_SET_KEYBIT, KEY_PAGEDOWN);

    struct uinput_setup configuracao;
    memset(&configuracao, 0, sizeof configuracao);
    configuracao.id.bustype = BUS_VIRTUAL;
    configuracao.id.vendor = 0x424F;  /* "BO" */
    configuracao.id.product = 0x4C4D; /* "LM" */
    snprintf(configuracao.name, UINPUT_MAX_NAME_SIZE, "rodamouse BoLinux");

    if (ioctl(fd, UI_DEV_SETUP, &configuracao) != 0 ||
        ioctl(fd, UI_DEV_CREATE) != 0) {
        close(fd);
        return -1;
    }

    return fd;
}

static void emitir(int teclado, int codigo, int valor)
{
    struct input_event evento;

    memset(&evento, 0, sizeof evento);
    evento.type = EV_KEY;
    evento.code = codigo;
    evento.value = valor;
    if (write(teclado, &evento, sizeof evento) != (ssize_t)sizeof evento)
        return;

    evento.type = EV_SYN;
    evento.code = SYN_REPORT;
    evento.value = 0;
    write(teclado, &evento, sizeof evento);
}

/* Injeta Shift+Page Up (para cima) ou Shift+Page Down (para baixo). */
static void rolar(int teclado, int para_cima)
{
    int tecla = para_cima ? KEY_PAGEUP : KEY_PAGEDOWN;

    emitir(teclado, KEY_LEFTSHIFT, 1);
    emitir(teclado, tecla, 1);
    emitir(teclado, tecla, 0);
    emitir(teclado, KEY_LEFTSHIFT, 0);
}

/* O sergra põe o teclado do console em modo bruto enquanto a janela está
 * aberta; nesse modo ele mesmo trata a roda. */
static int sergra_ativo(void)
{
    int fd = open(ARQUIVO_CONSOLE, O_RDONLY | O_NOCTTY);
    if (fd < 0)
        return 0;

    int modo = 0;
    int ativo = ioctl(fd, KDGKBMODE, &modo) == 0 && modo == K_MEDIUMRAW;
    close(fd);
    return ativo;
}

int rodamouse_executar(void)
{
    int mouse = abrir_mouse();
    if (mouse < 0)
        return 1;

    int teclado = criar_teclado();
    if (teclado < 0) {
        close(mouse);
        return 1;
    }

    unsigned char pacote[4];
    int posicao = 0;
    long long ultima_rolagem = 0;

    for (;;) {
        struct pollfd espera = { .fd = mouse, .events = POLLIN };

        if (poll(&espera, 1, -1) <= 0) {
            if (errno == EINTR)
                continue;
            break;
        }

        unsigned char dados[16];
        ssize_t lidos = read(mouse, dados, sizeof dados);
        if (lidos <= 0)
            continue;

        for (ssize_t i = 0; i < lidos; i++) {
            /* O primeiro byte do pacote sempre tem o bit 3 ligado. */
            if (posicao == 0 && !(dados[i] & 0x08))
                continue;

            pacote[posicao++] = dados[i];
            if (posicao < (int)sizeof pacote)
                continue;

            posicao = 0;
            int roda = (signed char)pacote[3];
            if (roda == 0 || sergra_ativo())
                continue;

            /* Rolagem controlada: no máximo uma meia tela por intervalo. */
            long long agora = agora_ms();
            if (agora - ultima_rolagem < INTERVALO_ROLAGEM_MS)
                continue;

            rolar(teclado, roda > 0);
            ultima_rolagem = agora;
        }
    }

    close(teclado);
    close(mouse);
    return 0;
}
