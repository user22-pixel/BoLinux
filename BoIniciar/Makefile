# BoIniciar - bootloader próprio do BoLinux (UEFI x86-64).
#
# Uso:
#   make            compila bin/BoIniciar.efi
#   make testes     compila e roda os testes de host
#   make limpar     remove os artefatos
#
# O executável EFI é um ELF compartilhado (código independente de posição)
# convertido para PE/COFF pelo objcopy, sem libc e sem dependências externas.

CC      ?= gcc
LD      ?= ld
OBJCOPY ?= objcopy

CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -ffreestanding -fPIC -fno-plt -fshort-wchar \
           -fno-stack-protector -fno-stack-check -mno-red-zone \
           -maccumulate-outgoing-args -MMD -MP -Wall -Wextra \
           -Wno-unused-parameter -Iinclude -I../UltraFS/include
LDFLAGS := -nostdlib -shared -Bsymbolic -Wl,-T,efi.lds -Wl,-e,efi_main \
           -Wl,--build-id=none
OBJCOPY_ARGS := --target=efi-app-x86_64 \
           -j .text -j .sdata -j .data -j .dynamic -j .dynsym -j .dynstr \
           -j .rodata -j .rel -j .rela -j .reloc

BIN     := bin
OBJ     := build
ALVO    := $(BIN)/BoIniciar.efi

# Núcleo portável do UltraFS, reutilizado como biblioteca de leitura.
ULTRAFS_SRC := $(wildcard ../UltraFS/src/ufs_*.c)
ULTRAFS_SRC := $(filter-out ../UltraFS/src/ufs_fsck.c \
                          ../UltraFS/src/ufs_expandir.c,$(ULTRAFS_SRC))

FONTES := src/principal.c src/efi_util.c src/libc.c src/tela.c src/menu.c \
          src/configuracao.c src/dispositivo.c src/ufs_leitor.c \
          src/carregador.c src/serial.c src/fonte.c src/log.c

OBJETOS := $(patsubst src/%.c,$(OBJ)/%.o,$(FONTES)) \
           $(patsubst ../UltraFS/src/%.c,$(OBJ)/ufs/%.o,$(ULTRAFS_SRC))

.PHONY: tudo testes limpar

tudo: $(ALVO)

$(ALVO): $(OBJETOS) $(OBJ)/gerar-reloc efi.lds | $(BIN)
	$(CC) $(LDFLAGS) -o $(OBJ)/BoIniciar.so $(OBJETOS)
	$(OBJ)/gerar-reloc $(OBJ)/BoIniciar.so $(OBJ)/reloc.bin
	$(OBJCOPY) --update-section .reloc=$(OBJ)/reloc.bin $(OBJ)/BoIniciar.so
	$(OBJCOPY) $(OBJCOPY_ARGS) $(OBJ)/BoIniciar.so $@
	@echo "BoIniciar: $@"

$(OBJ)/gerar-reloc: ferramentas/gerar-reloc.c | $(OBJ)
	$(CC) -O2 -Wall -Wextra -o $@ $<

$(OBJ)/%.o: src/%.c | $(OBJ)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJ)/ufs/%.o: ../UltraFS/src/%.c | $(OBJ)
	mkdir -p $(OBJ)/ufs
	$(CC) $(CFLAGS) -c -o $@ $<

$(BIN) $(OBJ):
	mkdir -p $@

-include $(OBJETOS:.o=.d)

testes: $(ALVO)
	$(MAKE) -C testes testes

limpar:
	rm -rf $(BIN) $(OBJ)
	$(MAKE) -C testes limpar 2>/dev/null || true
