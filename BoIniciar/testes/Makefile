# BoIniciar - testes de host (sem firmware).
#
# Os testes rodam no Linux do desenvolvedor: o leitor UltraFS usa um
# dispositivo de bloco falso apoiado em arquivo e a configuração é validada
# diretamente.

CC     ?= gcc
CFLAGS := -O2 -g -Wall -Wextra -I../include -I../../UltraFS/include
OBJ    := build

UFS_FONTES := $(filter-out ../../UltraFS/src/ufs_fsck.c \
                          ../../UltraFS/src/ufs_expandir.c, \
                          $(wildcard ../../UltraFS/src/ufs_*.c))

.PHONY: tudo testes limpar

tudo: $(OBJ)/teste_leitor $(OBJ)/teste_configuracao

testes: tudo
	./$(OBJ)/teste_configuracao
	./$(OBJ)/teste_leitor

$(OBJ)/teste_leitor: teste_leitor.c ../src/ufs_leitor.c $(UFS_FONTES) | $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

$(OBJ)/teste_configuracao: teste_configuracao.c ../src/configuracao.c | $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

$(OBJ):
	mkdir -p $@

limpar:
	rm -rf $(OBJ)
