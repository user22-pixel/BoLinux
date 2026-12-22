/* BoLinux - testes da libentrada: fila de dispositivos e protocolo legado. */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "entrada.h"

static int falhas;

#define VERIFICAR(condicao) \
    do { \
        if (!(condicao)) { \
            printf("  [FALHOU] %s (linha %d)\n", #condicao, __LINE__); \
            falhas++; \
        } else { \
            printf("  [ OK ] %s\n", #condicao); \
        } \
    } while (0)

int main(void)
{
    Entrada e;

    printf("Sem dispositivos:\n");
    VERIFICAR(entrada_iniciar(&e, "/nao/existe/input") == 0);
    VERIFICAR(entrada_total(&e) == 0);
    EntradaEvento eventos[16];
    VERIFICAR(entrada_ler(&e, eventos, 16) == 0);
    VERIFICAR(entrada_esperar(&e, 0) == -1);
    entrada_encerrar(&e);

    printf("Mouse legado (mousedev em uma fila):\n");
    const char *fila = "/tmp/bolinux-teste-entrada.fifo";
    unlink(fila);
    VERIFICAR(mkfifo(fila, 0600) == 0);
    VERIFICAR(entrada_iniciar(&e, "/nao/existe/input") == 0);
    VERIFICAR(entrada_abrir_mouse_legado(&e, fila) == 0);
    VERIFICAR(entrada_total(&e) == 1);
    VERIFICAR(e.legado == 2); /* a roda foi habilitada: pacotes de 4 bytes */

    VERIFICAR(entrada_esperar(&e, 10) == 0); /* nada para ler ainda */

    /* Pacote IMPS/2: botão esquerdo apertado, +5 em x, -3 em y, roda +1. */
    unsigned char pacote[] = { 0x09, 0x05, 0xFD, 0x01 };
    int fd = open(fila, O_RDWR);
    VERIFICAR(fd >= 0 && write(fd, pacote, sizeof pacote) == (ssize_t)sizeof pacote);
    VERIFICAR(entrada_esperar(&e, 100) == 1);

    int total = entrada_ler(&e, eventos, 16);
    VERIFICAR(total == 3);
    VERIFICAR(eventos[0].tipo == ENTRADA_MOUSE_MOVER);
    VERIFICAR(eventos[0].dx == 5);
    VERIFICAR(eventos[0].dy == -3);
    VERIFICAR(eventos[1].tipo == ENTRADA_MOUSE_RODA);
    VERIFICAR(eventos[1].dz == 1);
    VERIFICAR(eventos[2].tipo == ENTRADA_MOUSE_BOTAO);
    VERIFICAR(eventos[2].botoes == 1);

    /* Solta o botão e move de novo. */
    unsigned char segundo[] = { 0x08, 0xFE, 0x02, 0x00 };
    VERIFICAR(write(fd, segundo, sizeof segundo) == (ssize_t)sizeof segundo);
    total = entrada_ler(&e, eventos, 16);
    VERIFICAR(total >= 1);
    VERIFICAR(eventos[total - 1].tipo == ENTRADA_MOUSE_MOVER ||
              eventos[total - 1].tipo == ENTRADA_MOUSE_BOTAO);
    VERIFICAR(e.botoes == 0);

    close(fd);
    entrada_encerrar(&e);
    unlink(fila);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
