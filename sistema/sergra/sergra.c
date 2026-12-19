/* BoLinux - sergra: servidor gráfico mínimo.
 *
 * Sai do modo texto do console, configura o modo gráfico (Bochs VBE,
 * presente no QEMU) em 1366x768, pinta a tela de preto e volta ao texto
 * quando a tecla Alt Gr é pressionada.
 *
 * É um programa separado do shell: o comando "sergra" do bolsh o executa.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>

#include <linux/kd.h>

#define TERMINAL        "/dis/tty1"
#define DISPOSITIVO_MEM "/dis/mem"

#define LARGURA 1366
#define ALTURA  768
#define BITS    32

/* A área gráfica começa depois da memória VGA legada (256 KB), onde
 * ficam o texto e as fontes do console: assim ela nunca é apagada. */
#define DESLOCAMENTO_VGA 0x40000u

/* Portas do Bochs VBE e do controlador VGA. */
#define PORTA_INDICE 0x1CE
#define PORTA_DADOS  0x1CF

#define REG_ID              0
#define REG_LARGURA         1
#define REG_ALTURA          2
#define REG_BITS            3
#define REG_HABILITAR       4
#define REG_LARGURA_VIRTUAL 6
#define REG_ALTURA_VIRTUAL  7
#define REG_Y_OFFSET        9

#define ID_BOCHS_VBE         0xB0C0
#define HABILITAR_ATIVO      0x01
#define HABILITAR_LFB        0x40
#define HABILITAR_SEM_LIMPAR 0x80

/* Acesso à configuração PCI (para achar o endereço do framebuffer). */
#define PORTA_PCI_CONFIG 0xCF8
#define DISPOSITIVO_VGA  0x02 /* função 0, dispositivo 2, barramento 0 */

/* Código da tecla Alt Gr (Alt direito) no modo bruto do teclado. */
#define TECLA_ALT_GR 100

/* Registradores do controlador VGA: salvos antes de entrar no modo
 * gráfico e restaurados na saída, para o console voltar idêntico. */
struct EstadoVga {
    unsigned char misc;
    unsigned char sequenciador[5];
    unsigned char crtc[25];
    unsigned char grafico[9];
    unsigned char atributo[21];
};

static void salvar_vga(struct EstadoVga *estado)
{
    estado->misc = inb(0x3CC);

    for (int i = 0; i < 5; i++) {
        outb(i, 0x3C4);
        estado->sequenciador[i] = inb(0x3C5);
    }
    for (int i = 0; i < 25; i++) {
        outb(i, 0x3D4);
        estado->crtc[i] = inb(0x3D5);
    }
    for (int i = 0; i < 9; i++) {
        outb(i, 0x3CE);
        estado->grafico[i] = inb(0x3CF);
    }
    for (int i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(i, 0x3C0);
        estado->atributo[i] = inb(0x3C1);
    }
    inb(0x3DA);
    outb(0x20, 0x3C0);
}

static void restaurar_vga(const struct EstadoVga *estado)
{
    outb(estado->misc, 0x3C2);

    /* Desliga o vídeo e o sequenciador enquanto restaura. */
    outb(0x01, 0x3C4);
    outb(estado->sequenciador[1] | 0x20, 0x3C5);

    for (int i = 2; i < 5; i++) {
        outb(i, 0x3C4);
        outb(estado->sequenciador[i], 0x3C5);
    }

    outb(0x11, 0x3D4);
    outb(estado->crtc[17] & 0x7F, 0x3D5); /* desprotege os registradores */
    for (int i = 0; i < 25; i++) {
        outb(i, 0x3D4);
        outb(estado->crtc[i], 0x3D5);
    }
    for (int i = 0; i < 9; i++) {
        outb(i, 0x3CE);
        outb(estado->grafico[i], 0x3CF);
    }
    for (int i = 0; i < 21; i++) {
        inb(0x3DA);
        outb(i, 0x3C0);
        outb(estado->atributo[i], 0x3C0);
    }

    /* Religa o sequenciador e o vídeo. */
    outb(0x03, 0x3C4);
    outb(estado->sequenciador[1] & ~0x20, 0x3C5);
    inb(0x3DA);
    outb(0x20, 0x3C0);
}

static unsigned short ler_registro(unsigned short indice)
{
    outw(indice, PORTA_INDICE);
    return inw(PORTA_DADOS);
}

static void escrever_registro(unsigned short indice, unsigned short valor)
{
    outw(indice, PORTA_INDICE);
    outw(valor, PORTA_DADOS);
}

static unsigned int ler_pci(unsigned char registro)
{
    outl(0x80000000u | (DISPOSITIVO_VGA << 11) | (registro & 0xFC),
         PORTA_PCI_CONFIG);
    return inl(PORTA_PCI_CONFIG + 4);
}

/* Dados da tela gráfica em uso. */
static struct {
    unsigned int barra;        /* endereço físico do framebuffer */
    unsigned int inicio;       /* deslocamento da área visível */
    unsigned int linha;        /* bytes por linha */
    unsigned short largura;    /* largura efetiva (múltipla de 8) */
} tela;

static struct EstadoVga estado_vga;

/* Liga o modo gráfico com a resolução pedida. Retorna 0 em sucesso. */
static int ligar_modo_grafico(void)
{
    /* 4 portas: o acesso de 16 bits ao dado (0x1CF) alcança também 0x1D0. */
    if (ioperm(PORTA_INDICE, 4, 1) != 0)
        return -1;
    if (ioperm(PORTA_PCI_CONFIG, 8, 1) != 0)
        return -1;
    /* Registradores do controlador VGA (0x3C0-0x3DF). */
    if (ioperm(0x3C0, 0x20, 1) != 0)
        return -1;

    if ((ler_registro(REG_ID) & 0xFFF0) != ID_BOCHS_VBE)
        return -1;

    tela.barra = ler_pci(0x10) & ~0xFu;
    if (tela.barra == 0 || (ler_pci(0x10) & 0x1))
        return -1;

    salvar_vga(&estado_vga);

    escrever_registro(REG_HABILITAR, 0);
    escrever_registro(REG_LARGURA, LARGURA);
    escrever_registro(REG_ALTURA, ALTURA);
    escrever_registro(REG_BITS, BITS);
    escrever_registro(REG_HABILITAR,
                      HABILITAR_ATIVO | HABILITAR_LFB | HABILITAR_SEM_LIMPAR);

    /* O QEMU alinha a largura em múltiplos de 8: usa a largura efetiva. */
    tela.largura = ler_registro(REG_LARGURA);
    tela.linha = (unsigned int)tela.largura * (BITS / 8);

    /* A área visível fica depois da memória VGA legada. */
    unsigned int y_offset =
        (DESLOCAMENTO_VGA + tela.linha - 1) / tela.linha;
    escrever_registro(REG_LARGURA_VIRTUAL, tela.largura);
    escrever_registro(REG_Y_OFFSET, y_offset);
    tela.inicio = y_offset * tela.linha;

    return 0;
}

/* Volta ao modo texto do console. */
static void desligar_modo_grafico(void)
{
    escrever_registro(REG_HABILITAR, 0);
    restaurar_vga(&estado_vga);
}

/* Pinta a área visível de preto no framebuffer. Retorna 0 em sucesso. */
static int pintar_preto(void)
{
    int fd_mem = open(DISPOSITIVO_MEM, O_RDWR | O_SYNC);
    if (fd_mem < 0) {
        printf("sergra: não foi possível abrir %s: %s\n",
               DISPOSITIVO_MEM, strerror(errno));
        return -1;
    }

    unsigned int base = tela.barra + (tela.inicio & ~0xFFFu);
    size_t desvio = tela.inicio - (tela.inicio & ~0xFFFu);
    size_t tamanho = desvio + (size_t)tela.largura * ALTURA * (BITS / 8);

    unsigned char *memoria = mmap(NULL, tamanho, PROT_READ | PROT_WRITE,
                                  MAP_SHARED, fd_mem, base);
    if (memoria == MAP_FAILED) {
        printf("sergra: não foi possível mapear a memória de vídeo: %s\n",
               strerror(errno));
        close(fd_mem);
        return -1;
    }

    memset(memoria, 0, tamanho);
    munmap(memoria, tamanho);
    close(fd_mem);
    return 0;
}

/* Aguarda a tecla Alt Gr no terminal, lendo os códigos brutos. */
static void esperar_alt_gr(int fd_terminal)
{
    unsigned char tecla;

    for (;;) {
        ssize_t lidos = read(fd_terminal, &tecla, 1);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos != 1 || tecla == TECLA_ALT_GR)
            return;
    }
}

int main(void)
{
    int fd_terminal = open(TERMINAL, O_RDWR | O_NOCTTY);
    if (fd_terminal < 0) {
        printf("sergra: não foi possível abrir %s: %s\n",
               TERMINAL, strerror(errno));
        return 1;
    }

    /* Guarda o estado do teclado e do terminal, e passa a receber os
     * códigos brutos das teclas (necessário para detectar Alt Gr). */
    int modo_teclado = K_XLATE;
    ioctl(fd_terminal, KDGKBMODE, &modo_teclado);
    ioctl(fd_terminal, KDSKBMODE, K_MEDIUMRAW);

    struct termios termios_original;
    int termios_salvo = 0;
    if (tcgetattr(fd_terminal, &termios_original) == 0) {
        struct termios bruto = termios_original;
        cfmakeraw(&bruto);
        tcsetattr(fd_terminal, TCSANOW, &bruto);
        termios_salvo = 1;
    }

    if (ligar_modo_grafico() != 0) {
        printf("sergra: modo gráfico não disponível neste vídeo.\n");
    } else {
        pintar_preto();
        esperar_alt_gr(fd_terminal);
        desligar_modo_grafico();
    }

    tcflush(fd_terminal, TCIFLUSH);
    if (termios_salvo)
        tcsetattr(fd_terminal, TCSANOW, &termios_original);
    ioctl(fd_terminal, KDSKBMODE, modo_teclado);

    close(fd_terminal);
    return 0;
}
