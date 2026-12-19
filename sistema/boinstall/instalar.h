/* BoLinux - boinstall: instalação do sistema no disco. */
#ifndef BOLINUX_BOINSTALL_INSTALAR_H
#define BOLINUX_BOINSTALL_INSTALAR_H

typedef struct {
    const char *disco;   /* ex.: "/dis/sdb" */
    unsigned int inicio; /* primeiro setor da partição */
    unsigned int setores; /* tamanho da partição em setores de 512 bytes */
} ConfiguracaoInstalacao;

/* Executa a instalação completa. Retorna 0 em sucesso. */
int instalar_executar(const ConfiguracaoInstalacao *configuracao, int interativo);

#endif /* BOLINUX_BOINSTALL_INSTALAR_H */
