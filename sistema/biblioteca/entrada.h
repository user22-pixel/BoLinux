/* BoLinux - entrada: teclado, mouse e touchpad (libentrada.bib).
 *
 * Lê os dispositivos de entrada do kernel em /dev/input/event* (evdev) -
 * o caminho nativo do Linux para teclado, mouse e touchpad - e entrega
 * eventos prontos (tecla, movimento, botão, roda). Quando o evdev não
 * existe, aceita o dispositivo legado /dev/input/mice (mousedev).
 *
 * O diretório base é configurável porque no BoLinux o devtmpfs fica em
 * /dis (/dis/input/event0).
 *
 * Documentação: sistema/grafica/entrada/README.md
 */
#ifndef BOLINUX_ENTRADA_H
#define BOLINUX_ENTRADA_H

#include <stdint.h>

#define ENTRADA_MAX_DISPOSITIVOS 16
#define ENTRADA_NOME_MAX 64

/* Tipos de evento entregues. */
enum {
    ENTRADA_NENHUM = 0,
    ENTRADA_TECLA,        /* tecla pressionada/solta (código do kernel) */
    ENTRADA_MOUSE_MOVER,  /* deslocamento relativo dx/dy */
    ENTRADA_MOUSE_BOTAO,  /* botão pressionado/solto (máscara em "botoes") */
    ENTRADA_MOUSE_RODA    /* roda: dz positivo para cima */
};

/* Um evento de entrada já interpretado. */
typedef struct {
    int tipo;
    int codigo;        /* código da tecla (KEY_*) */
    int pressionada;   /* tecla/botão: 1 pressionada, 0 solta */
    uint32_t caractere;/* tecla imprimível (0 quando não há) */
    int dx, dy, dz;    /* mouse/roda */
    int botoes;        /* máscara atual: bit 0 esquerdo, 1 direito, 2 meio */
} EntradaEvento;

/* Um dispositivo aberto. */
typedef struct {
    int fd;
    int tipo;          /* 0 = mouse/ponteiro, 1 = teclado, 2 = outro */
    char nome[ENTRADA_NOME_MAX];
} EntradaDispositivo;

/* Estado da entrada: dispositivos abertos e modificadores ativos. */
typedef struct {
    EntradaDispositivo dispositivos[ENTRADA_MAX_DISPOSITIVOS];
    int total;
    int botoes;
    int shift;
    int ctrl;
    int alt;
    int altgr;
    int legado;        /* 1 = lendo o /dev/input/mice (mousedev) */
    unsigned char pacote[8];
    int no_pacote;
} Entrada;

/* Abre todos os dispositivos de /dev/input/event* sob "diretorio"
 * (ex.: "/dis/input"). Retorna a quantidade de dispositivos abertos. */
int entrada_iniciar(Entrada *e, const char *diretorio);

/* Abre o dispositivo legado de mouse (/dev/input/mice) quando o evdev não
 * oferece ponteiro. Retorna 0 em sucesso. */
int entrada_abrir_mouse_legado(Entrada *e, const char *caminho);

/* Descritores abertos (para select/poll). Devolve quantos. */
int entrada_descritores(const Entrada *e, int *fds, int maximo);

/* Lê os eventos disponíveis sem bloquear; devolve quantos entregou.
 * "eventos" deve ter espaço para "maximo". */
int entrada_ler(Entrada *e, EntradaEvento *eventos, int maximo);

/* Duração de um atraso em milissegundos (espera de eventos). */
int entrada_esperar(Entrada *e, int milissegundos);

/* Fecha tudo. */
void entrada_encerrar(Entrada *e);

/* Total de dispositivos abertos. */
int entrada_total(const Entrada *e);

/* Nome de um dispositivo (índice). */
const char *entrada_nome(const Entrada *e, int indice);

#endif /* BOLINUX_ENTRADA_H */
