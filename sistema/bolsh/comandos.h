/* BoLinux - declarações do shell bolsh e de seus comandos internos. */
#ifndef BOLINUX_COMANDOS_H
#define BOLINUX_COMANDOS_H

#include <stddef.h>

typedef struct Comando Comando;

struct Comando {
    const char *nome;      /* nome em português */
    const char *descricao;
    int (*funcao)(int argc, char **argv);
};

/* Tabela de comandos (tabela.c). */
const Comando *comandos_lista(size_t *quantidade);
const Comando *comando_buscar(const char *nome);

/* Identificação exibida na abertura do shell e pelo comando limpar. */
void exibir_identificacao(void);

/* 1 quando o shell roda dentro da janela do sergra (onde o comando
 * sergra não existe). */
int dentro_do_sergra(void);

/* Comandos internos, cada um em seu próprio arquivo em comandos/. */
int cmd_ajuda(int argc, char **argv);
int cmd_limpar(int argc, char **argv);
int cmd_desligar(int argc, char **argv);
int cmd_reiniciar(int argc, char **argv);
int cmd_sergra(int argc, char **argv);
int cmd_arquivos(int argc, char **argv);
int cmd_sair(int argc, char **argv);
int cmd_boinstall(int argc, char **argv);
int cmd_bop(int argc, char **argv);

/* Ajuda detalhada do bop (os subcomandos), mostrada pelo "ajuda" logo
 * abaixo do bop e pelo "bop" sem argumentos. "prefixo" é "bop " na lista
 * do ajuda (comandos completos) e "" no uso do próprio bop. */
void bop_ajuda(const char *prefixo);

/* Mensagem padrão de comando inválido/inexistente (usada pelo shell e
 * pelos comandos com subcomandos, como o bop). Devolve 127. */
int comando_invalido(const char *nome);

#endif /* BOLINUX_COMANDOS_H */
