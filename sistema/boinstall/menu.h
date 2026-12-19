/* BoLinux - boinstall: interface de terminal (menus e telas).
 *
 * Menus navegáveis com as setas, no estilo do archinstall, usando apenas
 * ANSI e termios: funciona no console de vídeo (tty1) e na serial (ttyS0).
 * A interface é monocromática: nenhuma cor é usada.
 */
#ifndef BOLINUX_BOINSTALL_MENU_H
#define BOLINUX_BOINSTALL_MENU_H

typedef struct {
    const char *rotulo;
    /* Texto do painel direito (menu_painel) ou detalhe do item.
     * Pode ter várias linhas separadas por '\n'; pode ser NULL. */
    const char *detalhe;
} ItemMenu;

/* Ativa/restaura o modo bruto do terminal. */
void tela_iniciar(void);
void tela_encerrar(void);

void tela_limpar(void);
void tela_cabecalho(const char *trilha, const char *titulo);

/* Menu de escolha simples: retorna o índice do item, ou -1 (q/ESC). */
int menu_escolher(const char *trilha, const char *titulo,
                  const ItemMenu *itens, int total);

/* Menu de duas colunas, como o do archinstall: a lista de opções fica à
 * esquerda e a configuração da opção selecionada à direita.
 * Retorna o índice do item, ou -1 (q/ESC). */
int menu_painel(const char *trilha, const char *titulo,
                const ItemMenu *itens, int total, int selecionado);

/* Mostra um texto e espera Enter. */
void tela_aviso(const char *trilha, const char *titulo, const char *texto);

/* Pergunta Sim/Não (padrão: Não). Retorna 1 para Sim. */
int tela_confirmar(const char *trilha, const char *titulo, const char *texto);

/* Barra de progresso na mesma linha (usa \r). */
void barra_progresso(const char *rotulo,
                     unsigned long long atual,
                     unsigned long long total);

#endif /* BOLINUX_BOINSTALL_MENU_H */
