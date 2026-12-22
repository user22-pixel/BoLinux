# BoLinux - bibliotecas gráficas próprias: compilação e testes.
#
# Cada biblioteca é um módulo independente em <módulo>/<módulo>.c, com o
# cabeçalho em ../biblioteca/<módulo>.h, a documentação em <módulo>/README.md
# e o teste individual em <módulo>/testes/teste_<módulo>.c.
#
# Uso:
#   make testes   compila e executa o teste de cada biblioteca
#   make limpar   apaga os binários dos testes
#
# A compilação do sistema (bibliotecas .bib na imagem) é feita pelo
# ../compilar.sh, que usa a mesma lista de fontes.

CC ?= gcc
CFLAGS ?= -O2 -Wall -Wextra
INC = -I../biblioteca
SAIDA ?= build-testes

TESTES = teste_buffer teste_render teste_fonte teste_texto \
         teste_entrada teste_compositor teste_aceleracao teste_grafica

BINARIOS = $(addprefix $(SAIDA)/,$(TESTES))

.PHONY: all testes limpar

all: testes

testes: $(BINARIOS)
	@for teste in $(TESTES); do \
		echo "== $$teste"; \
		./$(SAIDA)/$$teste || exit 1; \
	done

$(SAIDA):
	mkdir -p $(SAIDA)

$(SAIDA)/teste_buffer: buffer/testes/teste_buffer.c buffer/buffer.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_render: render/testes/teste_render.c render/render.c buffer/buffer.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_fonte: fonte/testes/teste_fonte.c fonte/fonte.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_texto: texto/testes/teste_texto.c texto/texto.c fonte/fonte.c render/render.c buffer/buffer.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_entrada: entrada/testes/teste_entrada.c entrada/entrada.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_compositor: compositor/testes/teste_compositor.c compositor/compositor.c buffer/buffer.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_aceleracao: aceleracao/testes/teste_aceleracao.c aceleracao/aceleracao.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

$(SAIDA)/teste_grafica: drm/testes/teste_grafica.c drm/grafica.c \
                        render/render.c buffer/buffer.c aceleracao/aceleracao.c | $(SAIDA)
	$(CC) $(CFLAGS) $(INC) -o $@ $^

limpar:
	rm -rf $(SAIDA)
