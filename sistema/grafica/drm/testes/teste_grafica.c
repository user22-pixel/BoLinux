/* BoLinux - testes da libgrafica no host (sem vídeo).
 *
 * O caminho DRM/KMS completo é verificado dentro do QEMU, no sistema real
 * (ferramentas/tela-qemu.py). Aqui: falha segura sem vídeo e desenho em
 * superfície de destino com deslocamento.
 */
#include <stdio.h>

#include "buffer.h"
#include "grafica.h"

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
    printf("Sem vídeo (host de teste):\n");
    int ligado = grafica_ligar();
    if (ligado == 0) {
        /* Caso a máquina de teste tenha vídeo: só confere o básico. */
        VERIFICAR(grafica_largura() > 0 && grafica_altura() > 0);
        VERIFICAR(grafica_video() != GRAFICA_VIDEO_NENHUM);
        grafica_desligar();
    } else {
        VERIFICAR(grafica_video() == GRAFICA_VIDEO_NENHUM);
        VERIFICAR(grafica_pintar_preto() == -1);
    }

    printf("Desenho em superfície com deslocamento:\n");
    BufferSuperficie s;
    buffer_criar(&s, 10, 10);

    VERIFICAR(grafica_definir_destino(&s, 2, 3) == 0);
    grafica_ponto(4, 5, 0xFF0000); /* -> (2, 2) na superfície */
    VERIFICAR(buffer_obter_pixel(&s, 2, 2) == 0xFFFF0000);
    VERIFICAR(grafica_obter_ponto(4, 5) == 0xFF0000);

    grafica_retangulo(2, 3, 2, 2, 0x00FF00); /* -> canto (0, 0) */
    VERIFICAR(buffer_obter_pixel(&s, 0, 0) == 0xFF00FF00);
    VERIFICAR(buffer_obter_pixel(&s, 1, 1) == 0xFF00FF00);

    grafica_copiar(2, 3, 5, 6, 2, 2); /* -> destino (3, 3) */
    VERIFICAR(buffer_obter_pixel(&s, 3, 3) == 0xFF00FF00);
    VERIFICAR(buffer_obter_pixel(&s, 4, 4) == 0xFF00FF00);

    grafica_bolinha(7, 7, 1, 0x0000FF); /* -> centro (5, 4) */
    VERIFICAR(buffer_obter_pixel(&s, 5, 4) == 0xFF0000FF);

    printf("Volta para a tela (inexistente no host):\n");
    VERIFICAR(grafica_definir_destino(NULL, 0, 0) == -1);

    buffer_destruir(&s);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
