/* BoLinux - entrada: teclado, mouse e touchpad (libentrada.bib).
 *
 * Leitura direta do protocolo evdev do kernel: cada dispositivo
 * /dev/input/eventN é identificado pelas capacidades (EVIOCGBIT) e lido
 * como fluxos de struct input_event. O mouse legado (/dev/input/mice) é
 * lido no formato IMPS/2.
 *
 * Documentação: sistema/grafica/entrada/README.md
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <unistd.h>

#include <linux/input.h>

#include "entrada.h"

/* Dispositivo é deste tipo se tiver o bit "codigo" em EV_KEY. */
static int tem_tecla(const unsigned char *bits, int codigo)
{
    return bits[codigo / 8] & (1u << (codigo % 8));
}

/* Classifica pelo que o dispositivo sabe fazer: ponteiro (botões do
 * mouse) ou teclado (letras). */
static int classificar(int fd)
{
    unsigned char bits[KEY_MAX / 8 + 1];
    memset(bits, 0, sizeof bits);

    if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0)
        return 2;

    if (tem_tecla(bits, BTN_LEFT) || tem_tecla(bits, BTN_TOUCH))
        return 0;
    if (tem_tecla(bits, KEY_A))
        return 1;
    return 2;
}

int entrada_iniciar(Entrada *e, const char *diretorio)
{
    if (e == NULL)
        return -1;
    memset(e, 0, sizeof *e);

    DIR *dir = opendir(diretorio);
    if (dir == NULL)
        return 0;

    char caminho[512];
    struct dirent *item;
    while ((item = readdir(dir)) != NULL && e->total < ENTRADA_MAX_DISPOSITIVOS) {
        if (strncmp(item->d_name, "event", 5) != 0)
            continue;

        snprintf(caminho, sizeof caminho, "%s/%s", diretorio, item->d_name);
        int fd = open(caminho, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;

        EntradaDispositivo *d = &e->dispositivos[e->total];
        d->fd = fd;
        d->tipo = classificar(fd);
        memset(d->nome, 0, sizeof d->nome);
        if (ioctl(fd, EVIOCGNAME(sizeof d->nome - 1), d->nome) < 0)
            snprintf(d->nome, sizeof d->nome, "%.*s", (int)sizeof d->nome - 1, item->d_name);
        e->total++;
    }

    closedir(dir);
    return e->total;
}

/* Liga o modo IMPS/2 (pacotes de 4 bytes, roda no último) do mousedev,
 * com a sequência padrão do protocolo PS/2. */
static int habilitar_roda(int fd)
{
    static const unsigned char sequencia[] = { 0xF3, 200, 0xF3, 100, 0xF3, 80 };
    unsigned char resposta[32];

    if (write(fd, sequencia, sizeof sequencia) != (ssize_t)sizeof sequencia)
        return 0;

    while (read(fd, resposta, sizeof resposta) > 0)
        ;
    return 1;
}

int entrada_abrir_mouse_legado(Entrada *e, const char *caminho)
{
    int fd = open(caminho, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -1;

    EntradaDispositivo *d = &e->dispositivos[e->total];
    d->fd = fd;
    d->tipo = 0;
    snprintf(d->nome, sizeof d->nome, "mousedev (legado)");
    e->total++;
    e->legado = habilitar_roda(fd) ? 2 : 1;
    return 0;
}

int entrada_descritores(const Entrada *e, int *fds, int maximo)
{
    int total = 0;
    for (int i = 0; i < e->total && total < maximo; i++)
        fds[total++] = e->dispositivos[i].fd;
    return total;
}

/* Converte um código de tecla do kernel em caractere (layout US simples,
 * com Shift). 0 quando a tecla não é imprimível. */
static uint32_t caractere_da_tecla(int codigo, int shift, int altgr)
{
    static const char simples[][2] = {
        [KEY_1] = {'1','!'}, [KEY_2] = {'2','@'}, [KEY_3] = {'3','#'},
        [KEY_4] = {'4','$'}, [KEY_5] = {'5','%'}, [KEY_6] = {'6','^'},
        [KEY_7] = {'7','&'}, [KEY_8] = {'8','*'}, [KEY_9] = {'9','('},
        [KEY_0] = {'0',')'}, [KEY_MINUS] = {'-','_'}, [KEY_EQUAL] = {'=','+'},
        [KEY_Q] = {'q','Q'}, [KEY_W] = {'w','W'}, [KEY_E] = {'e','E'},
        [KEY_R] = {'r','R'}, [KEY_T] = {'t','T'}, [KEY_Y] = {'y','Y'},
        [KEY_U] = {'u','U'}, [KEY_I] = {'i','I'}, [KEY_O] = {'o','O'},
        [KEY_P] = {'p','P'}, [KEY_LEFTBRACE] = {'[','{'}, [KEY_RIGHTBRACE] = {']','}'},
        [KEY_A] = {'a','A'}, [KEY_S] = {'s','S'}, [KEY_D] = {'d','D'},
        [KEY_F] = {'f','F'}, [KEY_G] = {'g','G'}, [KEY_H] = {'h','H'},
        [KEY_J] = {'j','J'}, [KEY_K] = {'k','K'}, [KEY_L] = {'l','L'},
        [KEY_SEMICOLON] = {';',':'}, [KEY_APOSTROPHE] = {'\'','"'},
        [KEY_GRAVE] = {'`','~'}, [KEY_BACKSLASH] = {'\\','|'},
        [KEY_Z] = {'z','Z'}, [KEY_X] = {'x','X'}, [KEY_C] = {'c','C'},
        [KEY_V] = {'v','V'}, [KEY_B] = {'b','B'}, [KEY_N] = {'n','N'},
        [KEY_M] = {'m','M'}, [KEY_COMMA] = {',','<'}, [KEY_DOT] = {'.','>'},
        [KEY_SLASH] = {'/','?'}, [KEY_SPACE] = {' ',' '},
    };
    /* Teclas com AltGr (layout brasileiro ABNT2 aproximado). */
    static const struct { int codigo; uint32_t caractere; } mapa_altgr[] = {
        { KEY_Q, 0x2F },      /* / */
        { KEY_W, 0x3F },      /* ? */
        { KEY_E, 0xB0 },      /* ° */
        { KEY_R, 0xAE },      /* ® */
        { KEY_T, 0x20AC },    /* € */
        { KEY_Y, 0x15D },     /* ŝ */
        { KEY_U, 0x1F6 },     /* Ƕ */
        { KEY_I, 0x17E },     /* ž */
        { KEY_P, 0xFE },      /* þ */
        { KEY_A, 0xE6 },      /* æ */
        { KEY_S, 0xF8 },      /* ø */
        { KEY_D, 0xF0 },      /* ð */
        { KEY_F, 0x111 },     /* đ */
        { KEY_G, 0x15E },    /* Ğ */
        { KEY_K, 0x2B8 },    /* ʸ */
        { KEY_Z, 0xAB },     /* « */
        { KEY_X, 0xBB },     /* » */
        { KEY_C, 0xA9 },     /* © */
        { KEY_V, 0xAE },     /* ® */
        { KEY_B, 0x2122 },   /* ™ */
        { KEY_N, 0xC2 },     /* Â */
        { KEY_M, 0xD2 },     /* Ò */
        { KEY_1, 0xB9 },     /* ¹ */
        { KEY_2, 0xB2 },     /* ² */
        { KEY_3, 0xB3 },     /* ³ */
        { KEY_4, 0xA3 },     /* £ */
        { KEY_5, 0xA2 },     /* ¢ */
        { KEY_6, 0xAC },     /* ¬ */
        { KEY_7, 0x7B },     /* { */
        { KEY_8, 0x5B },     /* [ */
        { KEY_9, 0x5D },     /* ] */
        { KEY_0, 0x7D },     /* } */
        { KEY_MINUS, 0x5C }, /* \ */
        { KEY_EQUAL, 0xA7 }, /* § */
    };

    if (altgr) {
        for (size_t i = 0; i < sizeof mapa_altgr / sizeof mapa_altgr[0]; i++)
            if (mapa_altgr[i].codigo == codigo)
                return mapa_altgr[i].caractere;
    }

    if (codigo < 0 || (size_t)codigo >= sizeof simples / sizeof simples[0])
        return 0;
    char c = simples[codigo][shift ? 1 : 0];
    return (unsigned char)c;
}

/* Atualiza modificadores; devolve 1 se a tecla era só um modificador. */
static int modificador(Entrada *e, int codigo, int pressionada)
{
    switch (codigo) {
    case KEY_LEFTSHIFT:
    case KEY_RIGHTSHIFT:
        e->shift = pressionada;
        return 1;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:
        e->ctrl = pressionada;
        return 1;
    case KEY_LEFTALT:
        e->alt = pressionada;
        return 1;
    case KEY_RIGHTALT:
        e->altgr = pressionada;
        return 1;
    }
    return 0;
}

/* Interpreta um struct input_event, preenchendo até "maximo" eventos.
 * Devolve quantos eventos gerou (0 ou mais). */
static int interpretar(Entrada *e, const struct input_event *ev,
                       EntradaEvento *saida, int *dx, int *dy, int *dz)
{
    switch (ev->type) {
    case EV_REL:
        if (ev->code == REL_X)
            *dx += ev->value;
        else if (ev->code == REL_Y)
            *dy += ev->value;
        else if (ev->code == REL_WHEEL)
            *dz += ev->value;
        return 0;

    case EV_KEY:
        if (ev->code == BTN_LEFT) {
            if (ev->value)
                e->botoes |= 1;
            else
                e->botoes &= ~1;
        } else if (ev->code == BTN_RIGHT) {
            if (ev->value)
                e->botoes |= 2;
            else
                e->botoes &= ~2;
        } else if (ev->code == BTN_MIDDLE) {
            if (ev->value)
                e->botoes |= 4;
            else
                e->botoes &= ~4;
        } else if (ev->code >= BTN_LEFT && ev->code <= BTN_TASK) {
            return 0;
        } else {
            if (modificador(e, ev->code, ev->value))
                return 0;
            if (saida == NULL)
                return 0;

            saida[0].tipo = ENTRADA_TECLA;
            saida[0].codigo = ev->code;
            saida[0].pressionada = ev->value != 0;
            saida[0].caractere = ev->value
                                     ? caractere_da_tecla(ev->code, e->shift, e->altgr)
                                     : 0;
            return 1;
        }

        if (saida == NULL)
            return 0;
        saida[0].tipo = ENTRADA_MOUSE_BOTAO;
        saida[0].botoes = e->botoes;
        saida[0].pressionada = ev->value != 0;
        saida[0].codigo = ev->code;
        return 1;

    default:
        return 0;
    }
}

int entrada_ler(Entrada *e, EntradaEvento *eventos, int maximo)
{
    int total = 0;
    int dx = 0, dy = 0, dz = 0;
    int botoes_antes = e->botoes;
    int indice_legado = e->legado ? e->total - 1 : -1;

    for (int i = 0; i < e->total; i++) {
        EntradaDispositivo *d = &e->dispositivos[i];
        unsigned char dados[256];
        ssize_t lidos;

        while ((lidos = read(d->fd, dados, sizeof dados)) > 0) {
            if (i == indice_legado) {
                /* Mouse legado: pacotes IMPS/2 de 3 ou 4 bytes. */
                int tamanho = e->legado == 2 ? 4 : 3;
                for (ssize_t b = 0; b < lidos; b++) {
                    if (e->no_pacote == 0 && !(dados[b] & 0x08))
                        continue;
                    e->pacote[e->no_pacote++] = dados[b];
                    if (e->no_pacote < tamanho)
                        continue;
                    e->no_pacote = 0;
                    dx += (signed char)e->pacote[1];
                    dy += (signed char)e->pacote[2];
                    if (tamanho == 4)
                        dz += (signed char)e->pacote[3];
                    e->botoes = e->pacote[0] & 0x07;
                }
                continue;
            }

            size_t quantidade = (size_t)lidos / sizeof(struct input_event);
            const struct input_event *lista = (const struct input_event *)dados;
            for (size_t k = 0; k < quantidade; k++) {
                if (total < maximo) {
                    total += interpretar(e, &lista[k], &eventos[total],
                                         &dx, &dy, &dz);
                } else {
                    /* Sem espaço: só mantém o estado (modificadores). */
                    interpretar(e, &lista[k], NULL, &dx, &dy, &dz);
                }
            }
        }
    }

    if ((dx != 0 || dy != 0) && total < maximo) {
        eventos[total].tipo = ENTRADA_MOUSE_MOVER;
        eventos[total].dx = dx;
        eventos[total].dy = dy;
        total++;
    }
    if (dz != 0 && total < maximo) {
        eventos[total].tipo = ENTRADA_MOUSE_RODA;
        eventos[total].dz = dz;
        total++;
    }
    /* O mouse legado não gera eventos EV_KEY: o botão é avisado aqui. */
    if (e->botoes != botoes_antes && total < maximo) {
        eventos[total].tipo = ENTRADA_MOUSE_BOTAO;
        eventos[total].botoes = e->botoes;
        total++;
    }

    return total;
}

int entrada_esperar(Entrada *e, int milissegundos)
{
    fd_set conjunto;
    FD_ZERO(&conjunto);
    int maior = -1;

    for (int i = 0; i < e->total; i++) {
        FD_SET(e->dispositivos[i].fd, &conjunto);
        if (e->dispositivos[i].fd > maior)
            maior = e->dispositivos[i].fd;
    }
    if (maior < 0)
        return -1;

    struct timeval tempo;
    tempo.tv_sec = milissegundos / 1000;
    tempo.tv_usec = (milissegundos % 1000) * 1000;
    return select(maior + 1, &conjunto, NULL, NULL, &tempo);
}

void entrada_encerrar(Entrada *e)
{
    for (int i = 0; i < e->total; i++)
        close(e->dispositivos[i].fd);
    e->total = 0;
}

int entrada_total(const Entrada *e)
{
    return e->total;
}

const char *entrada_nome(const Entrada *e, int indice)
{
    if (indice < 0 || indice >= e->total)
        return "";
    return e->dispositivos[indice].nome;
}
