/* BoLinux - testes da librender: primitivas 2D, recorte e transparência. */
#include <stdio.h>

#include "buffer.h"
#include "render.h"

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

static int eh_cor(BufferSuperficie *s, int x, int y, uint32_t cor)
{
    return buffer_obter_pixel(s, x, y) == cor;
}

int main(void)
{
    BufferSuperficie s;
    Render r;

    buffer_criar(&s, 32, 32);
    VERIFICAR(render_iniciar(&r, &s) == 0);

    printf("Ponto e retângulo:\n");
    render_ponto(&r, 1, 1, 0xFFFF0000);
    VERIFICAR(eh_cor(&s, 1, 1, 0xFFFF0000));
    render_retangulo(&r, 4, 4, 3, 2, 0xFF00FF00);
    VERIFICAR(eh_cor(&s, 4, 4, 0xFF00FF00));
    VERIFICAR(eh_cor(&s, 6, 5, 0xFF00FF00));
    VERIFICAR(eh_cor(&s, 7, 5, BUFFER_PRETO));

    printf("Recorte:\n");
    render_recortar(&r, 8, 8, 4, 4);
    render_retangulo(&r, 0, 0, 32, 32, 0xFF0000FF);
    VERIFICAR(eh_cor(&s, 8, 8, 0xFF0000FF));
    VERIFICAR(eh_cor(&s, 11, 11, 0xFF0000FF));
    VERIFICAR(eh_cor(&s, 12, 12, BUFFER_PRETO));
    VERIFICAR(eh_cor(&s, 7, 7, BUFFER_PRETO));
    render_sem_recorte(&r);

    printf("Linha:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    render_linha(&r, 0, 0, 10, 5, 0xFFFFFFFF);
    VERIFICAR(eh_cor(&s, 0, 0, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 10, 5, 0xFFFFFFFF));

    printf("Círculo:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    render_circulo(&r, 16, 16, 5, 0xFFFFFFFF);
    VERIFICAR(eh_cor(&s, 16, 16, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 21, 16, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 21, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 11, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 22, 16, BUFFER_PRETO));
    VERIFICAR(eh_cor(&s, 16, 22, BUFFER_PRETO));

    printf("Elipse:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    render_elipse(&r, 16, 16, 8, 3, 0xFFFFFFFF);
    VERIFICAR(eh_cor(&s, 24, 16, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 19, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 13, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 20, BUFFER_PRETO));

    printf("Polígono (triângulo):\n");
    buffer_preencher(&s, BUFFER_PRETO);
    int triangulo[] = { 16, 4, 4, 28, 28, 28 };
    render_poligono(&r, triangulo, 3, 0xFFFFFFFF);
    VERIFICAR(eh_cor(&s, 16, 26, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 16, 8, 0xFFFFFFFF));
    VERIFICAR(eh_cor(&s, 2, 2, BUFFER_PRETO));

    printf("Gradiente:\n");
    render_gradiente_vertical(&r, 0, 0, 4, 10, 0xFF000000, 0xFFFFFFFF);
    VERIFICAR(eh_cor(&s, 0, 0, 0xFF000000));
    VERIFICAR(eh_cor(&s, 0, 9, 0xFFFFFFFF));
    uint32_t meio = buffer_obter_pixel(&s, 0, 5);
    VERIFICAR((meio & 0xFF) > 0x60 && (meio & 0xFF) < 0xA0);

    printf("Imagem:\n");
    BufferSuperficie icone;
    buffer_criar(&icone, 2, 2);
    buffer_definir_pixel(&icone, 0, 0, 0xFFFF0000);
    buffer_definir_pixel(&icone, 1, 1, 0xFF00FF00);
    buffer_preencher(&s, BUFFER_PRETO);
    render_imagem(&r, &icone, 5, 5, 0, 0, 2, 2);
    VERIFICAR(eh_cor(&s, 5, 5, 0xFFFF0000));
    VERIFICAR(eh_cor(&s, 6, 6, 0xFF00FF00));
    VERIFICAR(eh_cor(&s, 7, 5, BUFFER_PRETO));

    printf("Imagem escalada:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    render_imagem_escalada(&r, &icone, 10, 10, 3);
    VERIFICAR(eh_cor(&s, 10, 10, 0xFFFF0000));
    VERIFICAR(eh_cor(&s, 12, 12, 0xFFFF0000));
    VERIFICAR(eh_cor(&s, 13, 13, 0xFF00FF00));
    buffer_destruir(&icone);

    printf("Transparência:\n");
    buffer_preencher(&s, 0xFF000000);
    render_ponto(&r, 0, 0, 0x80FFFFFF);
    uint32_t misturado = buffer_obter_pixel(&s, 0, 0);
    VERIFICAR((misturado & 0xFF) > 0x60 && (misturado & 0xFF) < 0xA0);

    buffer_destruir(&s);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
