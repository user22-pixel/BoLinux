/* BoLinux - testes da libbuffer: superfícies, recorte, cópia e alfa. */
#include <stdio.h>
#include <string.h>

#include "buffer.h"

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
    BufferSuperficie s;

    printf("Criação e pixels:\n");
    VERIFICAR(buffer_criar(&s, 8, 4) == 0);
    VERIFICAR(s.passo == 8 && s.largura == 8 && s.altura == 4);
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == BUFFER_PRETO);

    buffer_definir_pixel(&s, 3, 2, 0xFF112233);
    VERIFICAR(buffer_obter_pixel(&s, 3, 2) == 0xFF112233);
    VERIFICAR(buffer_obter_pixel(&s, 4, 2) == BUFFER_PRETO);

    printf("Fora da superfície:\n");
    buffer_definir_pixel(&s, -1, 0, BUFFER_BRANCO);
    buffer_definir_pixel(&s, 8, 0, BUFFER_BRANCO);
    VERIFICAR(buffer_obter_pixel(&s, -1, 0) == 0);
    VERIFICAR(buffer_obter_pixel(&s, 8, 0) == 0);

    printf("Preenchimento e recorte:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    buffer_preencher_retangulo(&s, -2, -2, 5, 5, BUFFER_BRANCO);
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == BUFFER_BRANCO);
    VERIFICAR(buffer_obter_pixel(&s, 2, 2) == BUFFER_BRANCO);
    VERIFICAR(buffer_obter_pixel(&s, 3, 3) == BUFFER_PRETO);

    printf("Cópia sobreposta:\n");
    buffer_preencher(&s, BUFFER_PRETO);
    for (int x = 0; x < 4; x++)
        buffer_definir_pixel(&s, x, 0, 0xFF000000u | (unsigned)x);
    buffer_copiar(&s, 1, 0, &s, 0, 0, 4, 1);
    VERIFICAR(buffer_obter_pixel(&s, 1, 0) == 0xFF000000);
    VERIFICAR(buffer_obter_pixel(&s, 2, 0) == 0xFF000001);
    VERIFICAR(buffer_obter_pixel(&s, 4, 0) == 0xFF000003);

    printf("Cópia com transparência:\n");
    buffer_preencher(&s, 0xFF000000);
    buffer_definir_pixel(&s, 0, 0, 0xFFFFFFFF);
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == 0xFFFFFFFF);

    BufferSuperficie frente;
    VERIFICAR(buffer_criar(&frente, 2, 1) == 0);
    buffer_preencher(&frente, 0x80FF0000); /* vermelho meio transparente */
    buffer_copiar_alfa(&s, 0, 0, &frente, 0, 0, 2, 1);
    /* O pixel (0, 0) era branco: vermelho por cima deixa rosa (verde e
     * azul caem pela metade). O (1, 0) era preto: vira vermelho pela metade. */
    uint32_t sobre_branco = buffer_obter_pixel(&s, 0, 0);
    VERIFICAR(((sobre_branco >> 16) & 0xFF) == 255);
    VERIFICAR(((sobre_branco >> 8) & 0xFF) > 100 && ((sobre_branco >> 8) & 0xFF) < 160);
    uint32_t misturado = buffer_obter_pixel(&s, 1, 0);
    VERIFICAR(((misturado >> 16) & 0xFF) > 100 && ((misturado >> 16) & 0xFF) < 160);
    VERIFICAR((misturado & 0xFF) < 130);
    buffer_destruir(&frente);

    printf("Retângulos:\n");
    BufferRetangulo a = { 10, 10, 5, 5 }, b = { 12, 12, 5, 5 };
    buffer_retangulo_juntar(&a, &b);
    VERIFICAR(a.x == 10 && a.y == 10 && a.largura == 7 && a.altura == 7);
    BufferRetangulo fora = { -3, -3, 50, 50 };
    VERIFICAR(buffer_recortar(&s, &fora) == 1);
    VERIFICAR(fora.x == 0 && fora.y == 0 && fora.largura == 8 && fora.altura == 4);
    BufferRetangulo nenhum = { 100, 100, 2, 2 };
    VERIFICAR(buffer_recortar(&s, &nenhum) == 0);

    printf("Superfície de memória externa:\n");
    uint32_t memoria[16] = { 0 };
    BufferSuperficie externa;
    VERIFICAR(buffer_criar_de_memoria(&externa, memoria, 4, 4, 4) == 0);
    buffer_definir_pixel(&externa, 1, 1, 0xFFABCDEF);
    VERIFICAR(memoria[5] == 0xFFABCDEF);
    buffer_destruir(&externa);
    VERIFICAR(memoria[5] == 0xFFABCDEF); /* não libera memória de outro */

    buffer_destruir(&s);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
