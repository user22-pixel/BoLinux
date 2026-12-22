/* BoLinux - fonte: carregamento e interpretação de fontes (libfonte.bib).
 *
 * Uma fonte no BoLinux é um conjunto de glifos de bitmap, cada um com
 * largura/altura fixas, mais um mapa unicode -> glifo. Formatos lidos:
 *
 *   - PSF1 e PSF2 (formato padrão de fonte de console do Linux), de arquivo
 *     ou de memória, com a tabela unicode quando presente;
 *   - a fonte do console do kernel (KDFONTOP + GIO_UNIMAP), que é a fonte
 *     herdada do BoIniciar/console.
 *
 * Esta biblioteca só carrega e interpreta a fonte: desenhar os glifos é
 * papel da librender/libtexto. Nenhuma biblioteca externa é usada.
 *
 * Documentação: sistema/grafica/fonte/README.md
 */
#ifndef BOLINUX_LIBFONTE_H
#define BOLINUX_LIBFONTE_H

#include <stddef.h>
#include <stdint.h>

/* Máximo de linhas de um glifo aceito pelos formatos suportados. */
#define FONTE_MAX_ALTURA 32

/* Par code point -> índice do glifo. */
typedef struct {
    uint32_t codigo;
    int glifo;
} FonteMapa;

typedef struct {
    int largura;            /* largura do glifo, em pixels */
    int altura;             /* altura do glifo, em pixels */
    int passo;              /* bytes por linha do glifo */
    int total_glifos;
    unsigned char *desenhos; /* total_glifos * altura * passo bytes */
    FonteMapa *mapa;        /* ordenado por código */
    int total_mapa;
    int altura_linha;       /* avanço vertical entre linhas de texto */
} Fonte;

/* Lê uma fonte PSF2 (com ou sem tabela unicode). Retorna 0 em sucesso. */
int fonte_carregar_psf2(Fonte *f, const void *dados, size_t tamanho);

/* Lê uma fonte PSF1 (256 ou 512 glifos). Retorna 0 em sucesso. */
int fonte_carregar_psf1(Fonte *f, const void *dados, size_t tamanho);

/* Lê um arquivo PSF1/PSF2 pelo cabeçalho. Retorna 0 em sucesso. */
int fonte_carregar_arquivo(Fonte *f, const char *caminho);

/* Obtém a fonte do console do kernel e o mapa unicode (KDFONTOP e
 * GIO_UNIMAP) de um terminal aberto. Sem fonte, monta uma reserva legível
 * (retângulo vazado) e retorna -1. */
int fonte_carregar_console(Fonte *f, int fd_console);

/* Libera a fonte. */
void fonte_destruir(Fonte *f);

/* Índice do glifo de um code point; -1 quando a fonte não o tem. */
int fonte_indice(const Fonte *f, uint32_t codigo);

/* Desenho de um glifo: "altura" linhas de "passo" bytes (bit 7 do primeiro
 * byte = pixel mais à esquerda). Devolve NULL para índice inválido. */
const unsigned char *fonte_desenho(const Fonte *f, int glifo);

/* Métricas. */
int fonte_largura(const Fonte *f);
int fonte_altura(const Fonte *f);
int fonte_altura_linha(const Fonte *f);

#endif /* BOLINUX_LIBFONTE_H */
