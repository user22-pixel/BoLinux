/* BoIniciar - saída e entrada pela porta serial (COM1, 16550).
 *
 * Usada como console de texto quando não há saída gráfica disponível
 * (por exemplo, QEMU com "-nographic") e como entrada alternativa de
 * teclado. Também é o canal de diagnóstico do bootloader.
 */
#include <stdint.h>

#include "serial.h"

#define PORTA_COM1 0x3F8

static inline void escrever_porta(uint16_t porta, uint8_t valor)
{
    __asm__ volatile("outb %0, %1" : : "a"(valor), "Nd"(porta));
}

static inline uint8_t ler_porta(uint16_t porta)
{
    uint8_t valor;
    __asm__ volatile("inb %1, %0" : "=a"(valor) : "Nd"(porta));
    return valor;
}

static int serial_pronta;

void serial_iniciar(void)
{
    /* Detecção: o registro de teste (scratch, offset 7) só existe quando há
     * um UART de verdade. Sem ele, o barramento devolve 0xFF e a leitura
     * pareceria sempre "com dados" - o menu ficaria preso em máquina real
     * sem porta serial. */
    escrever_porta(PORTA_COM1 + 7, 0xAA);
    if (ler_porta(PORTA_COM1 + 7) != 0xAA) {
        serial_pronta = 0;
        return;
    }

    escrever_porta(PORTA_COM1 + 1, 0x00); /* desabilita interrupções */
    escrever_porta(PORTA_COM1 + 3, 0x80); /* DLAB ligado */
    escrever_porta(PORTA_COM1 + 0, 0x01); /* divisor 1: 115200 bps */
    escrever_porta(PORTA_COM1 + 1, 0x00);
    escrever_porta(PORTA_COM1 + 3, 0x03); /* 8 bits, sem paridade, 1 parada */
    escrever_porta(PORTA_COM1 + 2, 0xC7); /* FIFO ligada e limpa */
    escrever_porta(PORTA_COM1 + 4, 0x0B); /* DTR, RTS e OUT2 */
    serial_pronta = 1;
}

void serial_escrever(char c)
{
    int tentativas = 100000;

    if (!serial_pronta)
        return;
    while ((ler_porta(PORTA_COM1 + 5) & 0x20) == 0 && tentativas-- > 0)
        ;
    escrever_porta(PORTA_COM1, (uint8_t)c);
}

void serial_imprimir(const char *texto)
{
    while (*texto != '\0')
        serial_escrever(*texto++);
}

int serial_ler_bruto(void)
{
    if (!serial_pronta)
        return -1;
    if ((ler_porta(PORTA_COM1 + 5) & 0x01) == 0)
        return -1;
    return (int)ler_porta(PORTA_COM1);
}
