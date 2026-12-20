/* BoLinux - boinstall: instalação do sistema no disco. */
#ifndef BOLINUX_BOINSTALL_INSTALAR_H
#define BOLINUX_BOINSTALL_INSTALAR_H

typedef struct {
    const char *disco;          /* ex.: "/dis/sdb" */
    unsigned int esp_inicio;    /* primeira partição: ESP (FAT, bootloader) */
    unsigned int esp_setores;   /* tamanho da ESP em setores de 512 bytes */
    unsigned int inicio;        /* segunda partição: sistema UltraFS */
    unsigned int setores;       /* tamanho da partição do sistema */
} ConfiguracaoInstalacao;

/* Executa a instalação completa. Retorna 0 em sucesso. */
int instalar_executar(const ConfiguracaoInstalacao *configuracao, int interativo);

#endif /* BOLINUX_BOINSTALL_INSTALAR_H */
