/* BoIniciar - biblioteca mínima de C para o bootloader (freestanding).
 *
 * O executável EFI não usa libc: estas são as funções de memória, texto e
 * formatação de que o bootloader e o núcleo do UltraFS precisam.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "boiniciar.h"

void *memcpy(void *destino, const void *origem, size_t n)
{
    unsigned char *d = destino;
    const unsigned char *o = origem;
    size_t i;

    for (i = 0; i < n; i++)
        d[i] = o[i];
    return destino;
}

void *memset(void *destino, int valor, size_t n)
{
    unsigned char *d = destino;
    size_t i;

    for (i = 0; i < n; i++)
        d[i] = (unsigned char)valor;
    return destino;
}

void *memmove(void *destino, const void *origem, size_t n)
{
    unsigned char *d = destino;
    const unsigned char *o = origem;
    size_t i;

    if (d == o || n == 0)
        return destino;
    if (d < o) {
        for (i = 0; i < n; i++)
            d[i] = o[i];
    } else {
        for (i = n; i > 0; i--)
            d[i - 1] = o[i - 1];
    }
    return destino;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    size_t i;

    for (i = 0; i < n; i++) {
        if (x[i] != y[i])
            return (int)x[i] - (int)y[i];
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;

    while (s[n] != '\0')
        n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (int)(unsigned char)*a - (int)(unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (a[i] != b[i])
            return (int)(unsigned char)a[i] - (int)(unsigned char)b[i];
        if (a[i] == '\0')
            return 0;
    }
    return 0;
}

char *strchr(const char *s, int c)
{
    while (*s != '\0') {
        if (*s == (char)c)
            return (char *)s;
        s++;
    }
    return (c == '\0') ? (char *)s : NULL;
}

char *strstr(const char *palheiro, const char *agulha)
{
    size_t n;

    if (*agulha == '\0')
        return (char *)palheiro;
    n = strlen(agulha);
    while (*palheiro != '\0') {
        if (*palheiro == *agulha && strncmp(palheiro, agulha, n) == 0)
            return (char *)palheiro;
        palheiro++;
    }
    return NULL;
}

char *strcpy(char *destino, const char *origem)
{
    char *d = destino;

    while ((*d++ = *origem++) != '\0')
        ;
    return destino;
}

char *strncpy(char *destino, const char *origem, size_t n)
{
    size_t i;

    for (i = 0; i < n && origem[i] != '\0'; i++)
        destino[i] = origem[i];
    for (; i < n; i++)
        destino[i] = '\0';
    return destino;
}

long strtol(const char *texto, char **fim, int base)
{
    long valor = 0;
    int negativo = 0;
    const char *p = texto;

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
        p++;
    if (*p == '-') {
        negativo = 1;
        p++;
    } else if (*p == '+') {
        p++;
    }
    if (base == 0) {
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        } else if (p[0] == '0') {
            base = 8;
        } else {
            base = 10;
        }
    } else if (base == 16 && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
    }

    for (;; p++) {
        int digito;
        if (*p >= '0' && *p <= '9')
            digito = *p - '0';
        else if (*p >= 'a' && *p <= 'z')
            digito = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'Z')
            digito = *p - 'A' + 10;
        else
            break;
        if (digito >= base)
            break;
        valor = valor * base + digito;
    }

    if (fim != NULL)
        *fim = (char *)p;
    return negativo ? -valor : valor;
}

/* -------------------------------------------------------------------------
 * Formatação de texto
 * ------------------------------------------------------------------------- */
struct saida {
    char  *destino;
    size_t capacidade;
    size_t escritos;
};

static void emitir(struct saida *s, char c)
{
    if (s->escritos + 1 < s->capacidade)
        s->destino[s->escritos] = c;
    s->escritos++;
}

static void emitir_texto(struct saida *s, const char *texto, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++)
        emitir(s, texto[i]);
}

static void emitir_numero(struct saida *s, unsigned long long valor,
                          unsigned base, int maiusculo, int largura,
                          int zeros, int esquerda)
{
    static const char minusculas[] = "0123456789abcdef";
    static const char maiusculas[] = "0123456789ABCDEF";
    const char *digitos = maiusculo ? maiusculas : minusculas;
    char buffer[32];
    int n = 0;
    int i;

    if (valor == 0)
        buffer[n++] = '0';
    while (valor != 0) {
        buffer[n++] = digitos[valor % base];
        valor /= base;
    }

    if (!esquerda) {
        for (i = n; i < largura; i++)
            emitir(s, zeros ? '0' : ' ');
    }
    for (i = n - 1; i >= 0; i--)
        emitir(s, buffer[i]);
    if (esquerda) {
        for (i = n; i < largura; i++)
            emitir(s, ' ');
    }
}

static void formatar(struct saida *s, const char *formato, va_list args)
{
    while (*formato != '\0') {
        int esquerda = 0, zeros = 0, comprimento = 0, largura = 0;

        if (*formato != '%') {
            emitir(s, *formato++);
            continue;
        }
        formato++;

        if (*formato == '-') { esquerda = 1; formato++; }
        if (*formato == '0')  { zeros = 1; formato++; }
        while (*formato >= '0' && *formato <= '9')
            largura = largura * 10 + (*formato++ - '0');
        for (;;) {
            if (*formato == 'l') {
                comprimento = comprimento ? 2 : 1;
                formato++;
                continue;
            }
            if (*formato == 'h') { formato++; continue; }
            if (*formato == 'z') { comprimento = 3; formato++; continue; }
            break;
        }

        switch (*formato) {
        case 'd':
        case 'i': {
            long long v;
            unsigned long long u;

            if (comprimento == 1)
                v = va_arg(args, long);
            else if (comprimento == 2)
                v = va_arg(args, long long);
            else if (comprimento == 3)
                v = (long long)va_arg(args, size_t);
            else
                v = va_arg(args, int);

            if (v < 0) {
                emitir(s, '-');
                u = (unsigned long long)(-(v + 1)) + 1;
            } else {
                u = (unsigned long long)v;
            }
            emitir_numero(s, u, 10, 0, largura, zeros, esquerda);
            break;
        }
        case 'u': {
            unsigned long long v;
            if (comprimento == 1)
                v = va_arg(args, unsigned long);
            else if (comprimento == 2)
                v = va_arg(args, unsigned long long);
            else if (comprimento == 3)
                v = va_arg(args, size_t);
            else
                v = va_arg(args, unsigned int);
            emitir_numero(s, v, 10, 0, largura, zeros, esquerda);
            break;
        }
        case 'x':
        case 'X': {
            unsigned long long v;
            if (comprimento == 1)
                v = va_arg(args, unsigned long);
            else if (comprimento == 2)
                v = va_arg(args, unsigned long long);
            else if (comprimento == 3)
                v = va_arg(args, size_t);
            else
                v = va_arg(args, unsigned int);
            emitir_numero(s, v, 16, *formato == 'X', largura, zeros, esquerda);
            break;
        }
        case 'p':
            emitir(s, '0');
            emitir(s, 'x');
            emitir_numero(s, (unsigned long long)(uintptr_t)va_arg(args, void *),
                          16, 0, largura, 1, esquerda);
            break;
        case 'c':
            emitir(s, (char)va_arg(args, int));
            break;
        case 's': {
            const char *texto = va_arg(args, const char *);
            if (texto == NULL)
                texto = "(nulo)";
            emitir_texto(s, texto, strlen(texto));
            break;
        }
        case '%':
            emitir(s, '%');
            break;
        case '\0':
            return;
        default:
            emitir(s, '%');
            emitir(s, *formato);
            break;
        }
        formato++;
    }
}

int vsnprintf(char *destino, size_t tamanho, const char *formato, va_list args)
{
    struct saida s;

    s.destino = destino;
    s.capacidade = tamanho;
    s.escritos = 0;
    formatar(&s, formato, args);
    if (tamanho > 0)
        destino[s.escritos < tamanho ? s.escritos : tamanho - 1] = '\0';
    return (int)s.escritos;
}

int snprintf(char *destino, size_t tamanho, const char *formato, ...)
{
    va_list args;
    int n;

    va_start(args, formato);
    n = vsnprintf(destino, tamanho, formato, args);
    va_end(args);
    return n;
}

int sprintf(char *destino, const char *formato, ...)
{
    va_list args;
    int n;

    va_start(args, formato);
    n = vsnprintf(destino, (size_t)-1, formato, args);
    va_end(args);
    return n;
}

/* O núcleo do UltraFS usa ufs_tempo_atual() ao gravar metadados. O bootloader
 * monta o volume somente para leitura, mas o símbolo precisa existir; usamos
 * o relógio do firmware quando disponível. */
#include <time.h>

time_t time(time_t *t)
{
    EFI_TIME agora;

    if (t != NULL)
        *t = 0;
    if (efi_st == NULL || efi_st->RuntimeServices == NULL)
        return 0;
    if (!efi_sucesso(efi_st->RuntimeServices->GetTime(&agora, NULL)))
        return 0;
    /* Dias desde 1970 pelo algoritmo civil-to-days (Howard Hinnant). */
    {
        long long y = agora.Ano;
        long long m = agora.Mes;
        long long era, yoe, doy, doe, dias;
        time_t segundos;

        if (m <= 2)
            y--;
        era = y / 400;
        yoe = y - era * 400;
        doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + agora.Dia - 1;
        doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        dias = era * 146097 + doe - 719468;

        segundos = (time_t)(dias * 86400 + agora.Hora * 3600 +
                            agora.Minuto * 60 + agora.Segundo);
        if (t != NULL)
            *t = segundos;
        return segundos;
    }
}
