/* BoLinux - boinstall: instalação do sistema no disco.
 *
 * Etapas: grava a GPT (ESP + sistema) e clona o disco do sistema ao
 * vivo (BoLinux.img, montado somente leitura em /imagem) para a partição,
 * ajusta a configuração do BoIniciar instalado (root=/dev/sda1, raiz em
 * leitura e escrita), expande o UltraFS até o fim da partição e sincroniza
 * os dados. O que o usuário alterou na RAM não é copiado: o disco recebe o
 * sistema padrão da imagem.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "disco.h"
#include "instalar.h"
#include "menu.h"

#define SETOR          512
#define TAMANHO_COPIA  (1024 * 1024)
#define PONTO_MONTAGEM "/alvo"

static void etapa(const char *texto)
{
    printf("  [boinstall] %s\n", texto);
    fflush(stdout);
}

static void falha(const char *texto)
{
    printf("  [boinstall] ERRO: %s\n", texto);
    fflush(stdout);
}

static int escrever_tudo(int descritor, const unsigned char *dados, size_t total)
{
    size_t feito = 0;

    while (feito < total) {
        ssize_t escritos = write(descritor, dados + feito, total - feito);
        if (escritos < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (escritos == 0)
            return -1;
        feito += (size_t)escritos;
    }

    return 0;
}

/* Ajusta o boiniciar.conf do alvo: o root= passa a apontar para a segunda
 * partição do disco de destino (o sistema instalado; a primeira é a ESP) e
 * "ro" vira "rw" (a raiz instalada grava, e a montagem em leitura e escrita
 * permite a recuperação do journal). Na inicialização, o BoIniciar troca o
 * root= pelo PARTUUID da partição encontrada. */
static int ajustar_boiniciar(const char *caminho, const char *disco)
{
    int descritor = open(caminho, O_RDWR);
    if (descritor < 0) {
        falha("não foi possível abrir o boiniciar.conf instalado");
        return -1;
    }

    char conteudo[8192];
    ssize_t lidos = read(descritor, conteudo, sizeof conteudo - 2);
    if (lidos <= 0) {
        close(descritor);
        falha("não foi possível ler o boiniciar.conf instalado");
        return -1;
    }
    conteudo[lidos] = '\0';

    char *posicao = strstr(conteudo, "root=");
    if (posicao == NULL) {
        close(descritor);
        return 0;
    }

    char novo[8193];
    size_t total;

    /* Um root=PARTUUID= explícito é respeitado. */
    if (strncmp(posicao + 5, "PARTUUID=", 9) != 0) {
        char *fim = posicao + 5;
        while (*fim != '\0' && *fim != ' ' && *fim != '\t' && *fim != '\n')
            fim++;

        const char *nome = disco_nome_base(disco);
        size_t tamanho_nome = strlen(nome);
        int termina_em_digito = tamanho_nome > 0 &&
            nome[tamanho_nome - 1] >= '0' && nome[tamanho_nome - 1] <= '9';

        /* Segunda partição do disco: a primeira é a ESP. */
        char raiz[96];
        snprintf(raiz, sizeof raiz, "root=/dev/%s%s2", nome,
                 termina_em_digito ? "p" : "");

        size_t antes = (size_t)(posicao - conteudo);
        snprintf(novo, sizeof novo, "%.*s%s%s", (int)antes, conteudo, raiz, fim);
        total = strlen(novo);
    } else {
        memcpy(novo, conteudo, (size_t)lidos + 1);
        total = (size_t)lidos;
    }

    /* Raiz instalada sobe em leitura e escrita. */
    {
        char *ro = strstr(novo, " ro ");
        if (ro != NULL)
            memcpy(ro, " rw ", 4);
    }

    int resultado = 0;
    if (lseek(descritor, 0, SEEK_SET) != 0 ||
        escrever_tudo(descritor, (const unsigned char *)novo, total + 1) != 0 ||
        ftruncate(descritor, (off_t)total + 1) != 0 ||
        fsync(descritor) != 0)
        resultado = -1;

    close(descritor);

    if (resultado != 0)
        falha("não foi possível ajustar o boiniciar.conf instalado");
    return resultado;
}

/* Copia a ESP do sistema em execução (primeira partição do disco de origem,
 * FAT com /EFI/BOOT/BOOTX64.EFI) para a primeira partição do destino. */
static int copiar_esp(const char *origem, const char *particao, unsigned int setores)
{
    int fonte = open(origem, O_RDONLY);
    if (fonte < 0) {
        falha("não foi possível abrir a ESP do sistema em execução");
        return -1;
    }

    int alvo = open(particao, O_WRONLY);
    if (alvo < 0) {
        falha("não foi possível abrir a partição ESP");
        close(fonte);
        return -1;
    }

    unsigned char *buffer = malloc(TAMANHO_COPIA);
    if (buffer == NULL) {
        falha("memória insuficiente");
        close(fonte);
        close(alvo);
        return -1;
    }

    unsigned long long total = (unsigned long long)setores * SETOR;
    unsigned long long feito = 0;
    int resultado = 0;

    while (feito < total) {
        size_t quero = total - feito < TAMANHO_COPIA
                           ? (size_t)(total - feito)
                           : TAMANHO_COPIA;

        ssize_t lidos = read(fonte, buffer, quero);
        if (lidos <= 0 || escrever_tudo(alvo, buffer, (size_t)lidos) != 0) {
            falha("falha durante a cópia da ESP");
            resultado = -1;
            break;
        }
        feito += (unsigned long long)lidos;
    }

    free(buffer);

    if (resultado == 0 && fsync(alvo) != 0) {
        falha("não foi possível sincronizar a ESP");
        resultado = -1;
    }

    close(fonte);
    close(alvo);
    return resultado;
}

/* Roda o ultrafs-expandir dentro do sistema ao vivo para crescer o UltraFS
 * instalado até o tamanho real da partição. */
static int expandir_sistema(const char *particao)
{
    pid_t pid;
    int estado;

    pid = fork();
    if (pid == 0) {
        execl("/programas/ultrafs-expandir", "ultrafs-expandir",
              particao, (char *)NULL);
        _exit(127);
    }

    if (pid < 0)
        return -1;
    if (waitpid(pid, &estado, 0) < 0)
        return -1;
    if (!WIFEXITED(estado) || WEXITSTATUS(estado) != 0)
        return -1;
    return 0;
}

int instalar_executar(const ConfiguracaoInstalacao *configuracao, int interativo)
{
    char dispositivo_vivo[64];
    char particao_origem[64];
    char esp_origem[64];

    if (!disco_ativo(dispositivo_vivo, sizeof dispositivo_vivo) ||
        !disco_raiz(particao_origem, sizeof particao_origem)) {
        falha("não foi possível identificar o disco do sistema em execução");
        return -1;
    }

    if (strcmp(dispositivo_vivo, configuracao->disco) == 0) {
        falha("o disco de destino é o disco em uso; escolha outro disco");
        return -1;
    }

    if (disco_caminho_particao(dispositivo_vivo, 1,
                               esp_origem, sizeof esp_origem) != 0) {
        falha("não foi possível identificar a ESP do sistema em execução");
        return -1;
    }

    unsigned long long tamanho_fonte = disco_tamanho(particao_origem);
    unsigned long long tamanho_disco = disco_tamanho(configuracao->disco);
    unsigned long long tamanho_particao = (unsigned long long)configuracao->setores * SETOR;

    if (tamanho_fonte == 0 || tamanho_disco == 0) {
        falha("não foi possível medir os discos");
        return -1;
    }

    if (tamanho_particao < tamanho_fonte) {
        falha("a partição é menor que o sistema em execução");
        return -1;
    }

    if (interativo) {
        tela_limpar();
        tela_cabecalho("Instalar", "Instalando o BoLinux");
    }

    printf("  Origem:  %s (%llu MiB)\n", particao_origem, tamanho_fonte / (1024 * 1024));
    printf("  Destino: %s (%llu MiB)\n\n",
           configuracao->disco, tamanho_disco / (1024 * 1024));

    sync();
    etapa("Gravando a tabela de partições (GPT: ESP + sistema)...");
    if (disco_gravar_gpt_esp(configuracao->disco,
                             configuracao->esp_inicio,
                             configuracao->esp_setores,
                             configuracao->inicio,
                             configuracao->setores) != 0) {
        falha("não foi possível gravar a tabela de partições");
        return -1;
    }

    etapa("Relendo a tabela de partições...");
    if (disco_reler(configuracao->disco) != 0) {
        falha("não foi possível reler a tabela de partições");
        return -1;
    }

    char esp[64];
    char particao[64];
    snprintf(esp, sizeof esp, "%s1", configuracao->disco);
    snprintf(particao, sizeof particao, "%s2", configuracao->disco);

    struct stat info;
    int apareceu = 0;
    for (int tentativa = 0; tentativa < 20 && !apareceu; tentativa++) {
        if (stat(esp, &info) == 0 && stat(particao, &info) == 0)
            apareceu = 1;
        else
            usleep(100000);
    }
    if (!apareceu) {
        falha("as novas partições não apareceram em /dis");
        return -1;
    }

    etapa("Gravando a ESP (bootloader UEFI)...");
    if (copiar_esp(esp_origem, esp, configuracao->esp_setores) != 0)
        return -1;

    etapa("Copiando o sistema para o disco...");
    int fonte = open(particao_origem, O_RDONLY);
    int alvo = open(particao, O_WRONLY);
    if (fonte < 0 || alvo < 0) {
        falha("não foi possível abrir os dispositivos");
        if (fonte >= 0)
            close(fonte);
        if (alvo >= 0)
            close(alvo);
        return -1;
    }

    unsigned char *buffer = malloc(TAMANHO_COPIA);
    if (buffer == NULL) {
        falha("memória insuficiente");
        close(fonte);
        close(alvo);
        return -1;
    }

    unsigned long long feito = 0;
    int resultado = 0;

    while (feito < tamanho_fonte) {
        size_t quero = tamanho_fonte - feito < TAMANHO_COPIA
                           ? (size_t)(tamanho_fonte - feito)
                           : TAMANHO_COPIA;

        ssize_t lidos = read(fonte, buffer, quero);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos <= 0 || escrever_tudo(alvo, buffer, (size_t)lidos) != 0) {
            falha("falha durante a cópia do sistema");
            resultado = -1;
            break;
        }

        feito += (unsigned long long)lidos;

        if (interativo)
            barra_progresso("Copiando", feito, tamanho_fonte);
    }

    free(buffer);

    if (interativo)
        printf("\n");
    else
        printf("  [boinstall] copiados %llu MiB\n", feito / (1024 * 1024));

    if (resultado == 0 && fsync(alvo) != 0) {
        falha("não foi possível sincronizar a partição de destino");
        resultado = -1;
    }

    close(fonte);
    close(alvo);

    if (resultado != 0)
        return -1;

    etapa("Ajustando a inicialização do sistema instalado...");
    mkdir(PONTO_MONTAGEM, 0755);

    if (mount(particao, PONTO_MONTAGEM, "ultrafs", 0, NULL) != 0) {
        char mensagem[256];
        snprintf(mensagem, sizeof mensagem,
                 "não foi possível montar a partição instalada: %s", strerror(errno));
        falha(mensagem);
        return -1;
    }

    /* O sistema instalado no disco não é "ao vivo": o marcador da imagem
     * não deve ir para o destino. */
    unlink(PONTO_MONTAGEM "/inicio/ao-vivo");

    resultado = ajustar_boiniciar(PONTO_MONTAGEM "/inicio/boiniciar.conf",
                                 configuracao->disco);

    if (umount(PONTO_MONTAGEM) != 0) {
        falha("não foi possível desmontar a partição instalada");
        resultado = -1;
    }

    if (resultado == 0) {
        etapa("Expandindo o UltraFS para toda a partição...");
        if (expandir_sistema(particao) != 0) {
            falha("não foi possível expandir o UltraFS");
            resultado = -1;
        }
    }

    sync();

    if (resultado == 0) {
        printf("\n  [boinstall] Instalação concluída com sucesso em %s!\n",
               configuracao->disco);
        fflush(stdout);
    }

    return resultado;
}
