/* BoIniciar - declarações internas do bootloader próprio do BoLinux. */
#ifndef BOINICIAR_H
#define BOINICIAR_H

#include "efi/efi.h"

#define BOINICIAR_NOME    "BoIniciar"
#define BOINICIAR_VERSAO  "0.1"

/* Tabela do sistema e imagem corrente, guardadas em principal.c. */
extern EFI_SYSTEM_TABLE *efi_st;
extern EFI_HANDLE        efi_imagem;

/* Utilitários de firmware (efi_util.c). */
void        efi_copiar_memoria(void *destino, const void *origem, UINTN tamanho);
void        efi_preencher_memoria(void *destino, UINTN tamanho, UINT8 valor);
EFI_STATUS  efi_alocar(UINTN tamanho, void **saida);
void        efi_liberar(void *ponteiro);
EFI_STATUS  efi_obter_protocolo(EFI_HANDLE handle, const EFI_GUID *guid,
                               void **interface);
const char *efi_descricao_status(EFI_STATUS status);
void        efi_imprimir(const char *texto);
void        efi_imprimir_linha(const char *texto);

/* Biblioteca mínima (libc.c) - o bootloader roda livre de libc (freestanding). */
size_t strlen(const char *s);
int    strcmp(const char *a, const char *b);
int    strncmp(const char *a, const char *b, size_t n);
char  *strchr(const char *s, int c);
char  *strstr(const char *palheiro, const char *agulha);
void  *memcpy(void *destino, const void *origem, size_t n);
void  *memset(void *destino, int valor, size_t n);
void  *memmove(void *destino, const void *origem, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
char  *strncpy(char *destino, const char *origem, size_t n);
char  *strcpy(char *destino, const char *origem);
long   strtol(const char *texto, char **fim, int base);
int    snprintf(char *destino, size_t tamanho, const char *formato, ...);
int    sprintf(char *destino, const char *formato, ...);

#endif /* BOINICIAR_H */
