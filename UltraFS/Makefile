# UltraFS - construção do núcleo, das ferramentas e dos testes.
#
# Alvos:
#   make            compila tudo em bin/ e build/
#   make testes     compila e roda os testes
#   make limpar     remove o que foi gerado
#   make kernel     integra o driver na árvore do kernel (se existir)

CC      ?= cc
CFLAGS  ?= -O2 -g -Wall -Wextra -std=c11
CPPFLAGS += -Iinclude -Iferramentas -D_GNU_SOURCE

SAIDA   := bin
OBJETOS := build

NUCLEO_FONTES := \
	src/ufs_crc32c.c \
	src/ufs_util.c \
	src/ufs_volume.c \
	src/ufs_bitmap.c \
	src/ufs_journal.c \
	src/ufs_inode.c \
	src/ufs_extent.c \
	src/ufs_diretorio.c \
	src/ufs_caminho.c \
	src/ufs_arquivo.c

FERRAMENTAS_FONTES := \
	src/ufs_mkfs.c \
	src/ufs_fsck.c \
	src/ufs_expandir.c

COMUM := ferramentas/comum.c

NUCLEO_OBJS := $(NUCLEO_FONTES:src/%.c=$(OBJETOS)/%.o) $(OBJETOS)/comum.o
FERRAMENTAS_OBJS := $(FERRAMENTAS_FONTES:src/%.c=$(OBJETOS)/%.o)
BIBLIOTECA := $(OBJETOS)/libultrafs.a

PROGRAMAS := $(SAIDA)/mkfs.ultrafs $(SAIDA)/fsck.ultrafs \
             $(SAIDA)/ultrafs-expandir $(SAIDA)/ultrafs

TESTES := $(SAIDA)/teste-crc32c $(SAIDA)/teste-nucleo $(SAIDA)/teste-journal

.PHONY: tudo testes kernel limpar
tudo: $(PROGRAMAS)

$(OBJETOS):
	mkdir -p $(OBJETOS)

$(SAIDA):
	mkdir -p $(SAIDA)

$(OBJETOS)/%.o: src/%.c | $(OBJETOS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(OBJETOS)/comum.o: ferramentas/comum.c | $(OBJETOS)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BIBLIOTECA): $(NUCLEO_OBJS) $(FERRAMENTAS_OBJS)
	$(AR) rcs $@ $(NUCLEO_OBJS) $(FERRAMENTAS_OBJS)

$(SAIDA)/mkfs.ultrafs: ferramentas/mkfs.ultrafs.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/fsck.ultrafs: ferramentas/fsck.ultrafs.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/ultrafs-expandir: ferramentas/ultrafs-expandir.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/ultrafs: ferramentas/ultrafs.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/teste-crc32c: testes/teste_crc32c.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/teste-nucleo: testes/teste_nucleo.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

$(SAIDA)/teste-journal: testes/teste_journal.c $(BIBLIOTECA) | $(SAIDA)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(BIBLIOTECA) -o $@

testes: $(PROGRAMAS) $(TESTES)
	./$(SAIDA)/teste-crc32c
	./$(SAIDA)/teste-nucleo
	./$(SAIDA)/teste-journal
	bash testes/testar.sh

# Integra o driver na árvore linux-7.3.9 do BoLinux (se presente).
kernel:
	bash scripts/integrar-kernel.sh

limpar:
	rm -rf $(OBJETOS) $(SAIDA)
