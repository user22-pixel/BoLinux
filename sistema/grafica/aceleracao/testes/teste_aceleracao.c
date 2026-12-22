/* BoLinux - testes da libaceleracao: detecção sem hardware. */
#include <stdio.h>
#include <string.h>

#include "aceleracao.h"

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
    Aceleracao a;

    printf("Sem DRM (ambiente de teste):\n");
    VERIFICAR(aceleracao_detectar(&a, "/nao/existe/card0", "/nao/existe/renderD128") == -1);
    VERIFICAR(a.disponivel == 0);
    VERIFICAR(a.software == 1);
    VERIFICAR(strcmp(aceleracao_driver(&a), "software") == 0);
    VERIFICAR(aceleracao_tem_scanout(&a) == 0);
    VERIFICAR(strstr(aceleracao_resumo(&a), "software") != NULL);

    printf("Caminhos nulos usam os padrões:\n");
    int resultado = aceleracao_detectar(&a, NULL, NULL);
    VERIFICAR(resultado == 0 || resultado == -1); /* depende do host */
    VERIFICAR(a.software == 1);

    printf(falhas == 0 ? "TODOS OS TESTES PASSARAM\n" : "FALHAS: %d\n", falhas);
    return falhas != 0;
}
