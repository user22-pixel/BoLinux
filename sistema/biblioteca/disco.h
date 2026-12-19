/* BoLinux - disco: acesso aos discos e tabela de partições (libdisco.bib).
 *
 * Biblioteca do sistema, instalada em /bib/libdisco.bib dentro do
 * BoLinux.img. Usada pelo instalador boinstall e pelo comando boinstall
 * do shell.
 */
#ifndef BOLINUX_DISCO_H
#define BOLINUX_DISCO_H

#include <stddef.h>

#define MAX_DISCOS   16
#define MAX_PARTICOES 4

typedef struct {
    char nome[32];   /* ex.: "sdb" */
    char caminho[64]; /* ex.: "/dis/sdb" */
    unsigned long long tamanho; /* em bytes */
} Disco;

typedef struct {
    int indice;          /* 1..4 */
    unsigned char status; /* 0x80 = ativa */
    unsigned char tipo;
    unsigned int inicio;  /* setor LBA */
    unsigned int setores;
} Particao;

/* Lista os discos encontrados em /dis, exceto o disco do sistema em uso. */
int discos_listar(Disco *lista, int maximo);

/* Caminho do disco do sistema em execução (ex.: "/dis/sda"). */
int disco_ativo(char *caminho, size_t tamanho);

/* Dispositivo real da raiz, sem remover a partição (ex.: "/dis/sda1"). */
int disco_raiz(char *caminho, size_t tamanho);

unsigned long long disco_tamanho(const char *caminho);

/* Lê as partições primárias das MBR. Retorna a quantidade (ou -1 em erro). */
int disco_ler_particoes(const char *caminho, Particao *particoes, int maximo);

/* Verifica se o disco (ou alguma partição dele) está montado. */
int disco_montado(const char *caminho);

/* Grava a MBR com uma partição ativa (FAT16 LBA) e o código de boot. */
int disco_gravar_mbr(const char *caminho,
                     unsigned int inicio,
                     unsigned int setores);

/* Pede ao kernel que releia a tabela de partições. */
int disco_reler(const char *caminho);

/* Nome do dispositivo sem o diretório: "/dis/sdb" -> "sdb". */
const char *disco_nome_base(const char *caminho);

/* Verdadeiro quando a raiz do sistema está em uma partição (sistema
 * instalado no disco), e não no disco inteiro do BoLinux.img ao vivo. */
int disco_raiz_eh_particao(void);

#endif /* BOLINUX_DISCO_H */
