/* BoLinux - testes da libcompositor: camadas, dano e transparência. */
#include <stdio.h>

#include "buffer.h"
#include "compositor.h"

static int falhas;

#define VERIFICAR(condicao) \
    do { \
        if (!(condicao)) { \
            printf("  [FALHOU] %s (linha %d)\n", #condicao, __LINE__); \
            falhas++; \
        } else { \
            printf("  [ OK ] %s\n", #condicao); \
        } \
    } while (0)

int main(void)
{
    BufferSuperficie tela, janela_a, janela_b;
    Compositor c;

    buffer_criar(&tela, 20, 10);
    buffer_criar(&janela_a, 6, 4);
    buffer_criar(&janela_b, 4, 3);
    buffer_preencher(&janela_a, 0xFFFF0000); /* vermelho opaco */
    buffer_preencher(&janela_b, 0x800000FF); /* azul meio transparente */

    printf("Início e camadas:\n");
    VERIFICAR(compositor_iniciar(&c, &tela, 0xFF000000) == 0);
    int a = compositor_adicionar(&c, &janela_a, 2, 2, 255);
    int b = compositor_adicionar(&c, &janela_b, 5, 3, 255);
    VERIFICAR(a == 0 && b == 1);
    VERIFICAR(c.total == 2);

    printf("Composição do dano:\n");
    compositor_danificar_tudo(&c);
    compositor_compor(&c);
    VERIFICAR(buffer_obter_pixel(&tela, 2, 2) == 0xFFFF0000);
    VERIFICAR(buffer_obter_pixel(&tela, 0, 0) == 0xFF000000);
    /* Onde as duas se sobrepõem, a de cima (azul translúcida) mistura. */
    uint32_t sobreposto = buffer_obter_pixel(&tela, 5, 3);
    VERIFICAR((sobreposto & 0xFF) > 0x60 && (sobreposto & 0xFF) < 0xA0);
    VERIFICAR(((sobreposto >> 16) & 0xFF) > 0x60);

    printf("Ordem (topo por último):\n");
    buffer_preencher(&tela, 0xFF000000);
    compositor_danificar_tudo(&c);
    compositor_compor(&c);
    VERIFICAR(buffer_obter_pixel(&tela, 4, 2) == 0xFFFF0000); /* só a A */

    printf("Mover camada danifica a área antiga e a nova:\n");
    buffer_preencher(&tela, 0xFF000000);
    compositor_danificar_tudo(&c);
    compositor_compor(&c);
    compositor_mover(&c, 0, 10, 6);
    VERIFICAR(c.dano.x <= 2 && c.dano.y <= 2);
    VERIFICAR(c.dano.x + c.dano.largura >= 16);
    VERIFICAR(c.dano.y + c.dano.altura >= 10);
    compositor_compor(&c);
    VERIFICAR(buffer_obter_pixel(&tela, 2, 2) == 0xFF000000);
    VERIFICAR(buffer_obter_pixel(&tela, 10, 6) == 0xFFFF0000);

    printf("Elevar:\n");
    compositor_elevar(&c, 0);
    VERIFICAR(c.camadas[1].superficie == &janela_a);

    printf("Remover:\n");
    compositor_remover(&c, 1);
    VERIFICAR(c.total == 1);
    VERIFICAR(c.camadas[0].superficie == &janela_b);

    printf("Opacidade global:\n");
    buffer_preencher(&tela, 0xFF000000);
    compositor_danificar_tudo(&c);
    c.camadas[0].opacidade = 128;
    compositor_compor(&c);
    uint32_t parcial = buffer_obter_pixel(&tela, 5, 3);
    VERIFICAR((parcial & 0xFF) > 0x30 && (parcial & 0xFF) < 0x90);

    buffer_destruir(&tela);
    buffer_destruir(&janela_a);
    buffer_destruir(&janela_b);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
