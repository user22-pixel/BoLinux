/* BoLinux - boinstall: instalação do sistema no disco.
 *
 * Etapas: grava a MBR com uma partição ativa, clona o disco do sistema ao
 * vivo (BoLinux.img, montado somente leitura em /imagem) para a partição,
 * ajusta a configuração do SYSLINUX instalado (root=/dev/sda1, raiz em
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

/* Deslocamento do UltraFS dentro da imagem, gerado por compilar.sh. */
#if defined(__has_include)
#if __has_include("deslocamento.h")
#include "deslocamento.h"
#endif
#endif
#ifndef BOLINUX_DESLOCAMENTO_IMAGEM
#define BOLINUX_DESLOCAMENTO_IMAGEM (16ULL * 1024 * 1024)
#endif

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

/* Ajusta o syslinux.cfg do alvo: "root=/dev/sda" vira "root=/dev/sda1"
 * (a raiz instalada é a partição) e "ro" vira "rw" (a raiz instalada grava,
 * e a montagem em leitura e escrita permite a recuperação do journal). */
static int ajustar_syslinux(const char *caminho)
{
    int descritor = open(caminho, O_RDWR);
    if (descritor < 0) {
        falha("não foi possível abrir o syslinux.cfg instalado");
        return -1;
    }

    char conteudo[8192];
    ssize_t lidos = read(descritor, conteudo, sizeof conteudo - 2);
    if (lidos <= 0) {
        close(descritor);
        falha("não foi possível ler o syslinux.cfg instalado");
        return -1;
    }
    conteudo[lidos] = '\0';

    static const char marca[] = "root=/dev/sda";
    char *posicao = strstr(conteudo, marca);

    while (posicao != NULL) {
        char seguinte = posicao[sizeof marca - 1];
        if (seguinte == ' ' || seguinte == '\t' ||
            seguinte == '\n' || seguinte == '\0')
            break;
        posicao = strstr(posicao + 1, marca);
    }

    if (posicao == NULL) {
        /* Nada a ajustar (por exemplo, já aponta para /dev/sda1). */
        close(descritor);
        return 0;
    }

    size_t deslocamento = (size_t)(posicao - conteudo) + sizeof marca - 1;
    char novo[8193];

    memcpy(novo, conteudo, deslocamento);
    novo[deslocamento] = '1';
    memcpy(novo + deslocamento + 1, conteudo + deslocamento,
           (size_t)lidos - deslocamento);
    novo[lidos + 1] = '\0';

    /* Raiz instalada sobe em leitura e escrita. */
    {
        char *ro = strstr(novo, " ro ");
        if (ro != NULL)
            memcpy(ro, " rw ", 4);
    }

    int resultado = 0;
    if (lseek(descritor, 0, SEEK_SET) != 0 ||
        escrever_tudo(descritor, (const unsigned char *)novo, (size_t)lidos + 1) != 0 ||
        ftruncate(descritor, (off_t)lidos + 1) != 0 ||
        fsync(descritor) != 0)
        resultado = -1;

    close(descritor);

    if (resultado != 0)
        falha("não foi possível ajustar o syslinux.cfg instalado");
    return resultado;
}

/* Roda o ultrafs-expandir dentro do sistema ao vivo para crescer o UltraFS
 * instalado até o tamanho real da partição. */
static int expandir_sistema(const char *particao)
{
    char deslocamento[32];
    pid_t pid;
    int estado;

    snprintf(deslocamento, sizeof deslocamento, "%llu",
             (unsigned long long)BOLINUX_DESLOCAMENTO_IMAGEM);

    pid = fork();
    if (pid == 0) {
        execl("/programas/ultrafs-expandir", "ultrafs-expandir",
              "--deslocamento", deslocamento, particao, (char *)NULL);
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

    if (!disco_ativo(dispositivo_vivo, sizeof dispositivo_vivo)) {
        falha("não foi possível identificar o disco do sistema em execução");
        return -1;
    }

    if (strcmp(dispositivo_vivo, configuracao->disco) == 0) {
        falha("o disco de destino é o disco em uso; escolha outro disco");
        return -1;
    }

    unsigned long long tamanho_fonte = disco_tamanho(dispositivo_vivo);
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

    printf("  Origem:  %s (%llu MiB)\n", dispositivo_vivo, tamanho_fonte / (1024 * 1024));
    printf("  Destino: %s (%llu MiB)\n\n",
           configuracao->disco, tamanho_disco / (1024 * 1024));

    sync();
    etapa("Gravando a tabela de partições (MBR)...");
    if (disco_gravar_mbr(configuracao->disco,
                         configuracao->inicio,
                         configuracao->setores) != 0) {
        falha("não foi possível gravar a MBR");
        return -1;
    }

    etapa("Relendo a tabela de partições...");
    if (disco_reler(configuracao->disco) != 0) {
        falha("não foi possível reler a tabela de partições");
        return -1;
    }

    char particao[64];
    snprintf(particao, sizeof particao, "%s1", configuracao->disco);

    struct stat info;
    int apareceu = 0;
    for (int tentativa = 0; tentativa < 20 && !apareceu; tentativa++) {
        if (stat(particao, &info) == 0)
            apareceu = 1;
        else
            usleep(100000);
    }
    if (!apareceu) {
        falha("a nova partição não apareceu em /dis");
        return -1;
    }

    etapa("Copiando o sistema para o disco...");
    int fonte = open(dispositivo_vivo, O_RDONLY);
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

    /* O setor 0 da partição é uma VBR FAT: o campo "setores ocultos" do BPB
     * precisa apontar para o início real da partição no disco. */
    if (resultado == 0) {
        unsigned char oculto[4] = {
            (unsigned char)(configuracao->inicio & 0xFF),
            (unsigned char)((configuracao->inicio >> 8) & 0xFF),
            (unsigned char)((configuracao->inicio >> 16) & 0xFF),
            (unsigned char)((configuracao->inicio >> 24) & 0xFF),
        };
        if (pwrite(alvo, oculto, 4, 0x1C) != 4) {
            falha("não foi possível ajustar a VBR da partição");
            resultado = -1;
        }
    }

    close(fonte);
    close(alvo);

    if (resultado != 0)
        return -1;

    etapa("Ajustando a inicialização do sistema instalado...");
    mkdir(PONTO_MONTAGEM, 0755);

    if (mount(particao, PONTO_MONTAGEM, "vfat", 0, NULL) != 0) {
        char mensagem[256];
        snprintf(mensagem, sizeof mensagem,
                 "não foi possível montar a partição instalada: %s", strerror(errno));
        falha(mensagem);
        return -1;
    }

    resultado = ajustar_syslinux(PONTO_MONTAGEM "/syslinux/syslinux.cfg");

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
