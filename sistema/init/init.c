/* BoLinux - processo init (PID 1).
 *
 * Responsabilidades desta primeira versão:
 *   - escolher o modo de execução: ao vivo (RAM) ou instalado (disco);
 *   - montar os sistemas de arquivos virtuais (/dis e /info);
 *   - definir o nome da máquina;
 *   - exibir a identificação da distribuição;
 *   - abrir um terminal interativo (bolsh) nos consoles disponíveis;
 *   - recolher processos encerrados e reabrir o terminal (como um getty).
 *
 * No modo ao vivo (BoLinux.img) o sistema é copiado para um tmpfs e a
 * raiz passa a ser a memória RAM: nada é gravado no disco e as alterações
 * somem ao reiniciar. A imagem original fica montada somente leitura em
 * /imagem. No sistema instalado a raiz é a partição do disco e as
 * alterações são gravadas nela.
 *
 * O bolsh é um programa de espaço de usuário totalmente separado do
 * kernel: o init apenas o inicia com execve (chamada de sistema). O
 * kernel não contém nem conhece o shell.
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "disco.h"
#include "versao.h"

#define SHELL_PADRAO "/programas/bolsh"

/* No modo ao vivo a árvore do BoLinux.img é copiada para cá (tmpfs) e a
 * imagem original passa a ficar em /imagem, somente leitura. */
#define PONTO_RAM    "/memoria"
#define PONTO_IMAGEM "/imagem"

struct Terminal {
    const char *caminho;
    pid_t pid;
};

/* Consoles abertos na inicialização: vídeo (tty1) e serial (ttyS0).
 * A ordem não importa; cada um recebe um shell independente. */
static struct Terminal terminais[] = {
    { "/dis/tty1", 0 },
    { "/dis/ttyS0", 0 },
};

#define TOTAL_TERMINAIS (sizeof(terminais) / sizeof(terminais[0]))

static void pausar(long milissegundos)
{
    struct timespec espera;
    espera.tv_sec = milissegundos / 1000;
    espera.tv_nsec = (milissegundos % 1000) * 1000000L;
    nanosleep(&espera, NULL);
}

static void montar(const char *fonte, const char *alvo, const char *tipo)
{
    if (mount(fonte, alvo, tipo, 0, NULL) != 0 && errno != EBUSY) {
        fprintf(stderr, "[init] aviso: não foi possível montar %s em %s: %s\n",
                fonte, alvo, strerror(errno));
    }
}

/* Junta um nome a um caminho base ("/" vira "/nome"). */
static void juntar(char *saida, size_t tamanho, const char *base, const char *nome)
{
    if (strcmp(base, "/") == 0)
        snprintf(saida, tamanho, "/%s", nome);
    else
        snprintf(saida, tamanho, "%s/%s", base, nome);
}

/* Copia um arquivo comum preservando o modo. */
static int copiar_arquivo(const char *origem, const char *destino, const struct stat *info)
{
    int fonte = open(origem, O_RDONLY);
    if (fonte < 0)
        return -1;

    int alvo = open(destino, O_WRONLY | O_CREAT | O_TRUNC, info->st_mode & 07777);
    if (alvo < 0) {
        close(fonte);
        return -1;
    }

    char buffer[65536];
    int resultado = 0;

    for (;;) {
        ssize_t lidos = read(fonte, buffer, sizeof buffer);
        if (lidos < 0 && errno == EINTR)
            continue;
        if (lidos <= 0) {
            if (lidos < 0)
                resultado = -1;
            break;
        }

        ssize_t feito = 0;
        while (feito < lidos) {
            ssize_t pedaco = write(alvo, buffer + feito, (size_t)(lidos - feito));
            if (pedaco < 0 && errno == EINTR)
                continue;
            if (pedaco <= 0) {
                resultado = -1;
                break;
            }
            feito += pedaco;
        }
        if (resultado != 0)
            break;
    }

    if (resultado == 0 && fchmod(alvo, info->st_mode & 07777) != 0)
        resultado = -1;

    close(alvo);
    close(fonte);
    return resultado;
}

/* Copia recursivamente a árvore do sistema. No primeiro nível pula os
 * sistemas de arquivos montados (/dev, /dis, /info) e o próprio tmpfs. */
static int copiar_arvore(const char *origem, const char *destino, int nivel)
{
    DIR *diretorio = opendir(origem);
    if (diretorio == NULL)
        return -1;

    int resultado = 0;
    struct dirent *entrada;

    while ((entrada = readdir(diretorio)) != NULL) {
        if (strcmp(entrada->d_name, ".") == 0 || strcmp(entrada->d_name, "..") == 0)
            continue;

        if (nivel == 0 && (strcmp(entrada->d_name, "dev") == 0 ||
                           strcmp(entrada->d_name, "dis") == 0 ||
                           strcmp(entrada->d_name, "info") == 0 ||
                           strcmp(entrada->d_name, "memoria") == 0))
            continue;

        char no_origem[512];
        char no_destino[512];
        juntar(no_origem, sizeof no_origem, origem, entrada->d_name);
        juntar(no_destino, sizeof no_destino, destino, entrada->d_name);

        struct stat info;
        if (lstat(no_origem, &info) != 0)
            continue;

        int erro = 0;
        if (S_ISDIR(info.st_mode)) {
            if (mkdir(no_destino, info.st_mode & 07777) != 0 && errno != EEXIST)
                erro = -1;
            else
                erro = copiar_arvore(no_origem, no_destino, nivel + 1);
        } else if (S_ISREG(info.st_mode)) {
            erro = copiar_arquivo(no_origem, no_destino, &info);
        } else if (S_ISLNK(info.st_mode)) {
            char alvo[512];
            ssize_t tamanho = readlink(no_origem, alvo, sizeof alvo - 1);
            if (tamanho < 0) {
                erro = -1;
            } else {
                alvo[tamanho] = '\0';
                if (symlink(alvo, no_destino) != 0)
                    erro = -1;
            }
        }

        if (erro != 0) {
            fprintf(stderr, "[init] aviso: falha ao copiar %s: %s\n",
                    no_origem, strerror(errno));
            resultado = -1;
        }
    }

    closedir(diretorio);
    return resultado;
}

/* Modo ao vivo: copia o sistema inteiro para um tmpfs e troca a raiz para
 * ele. A imagem original fica em /imagem, somente leitura. Retorna 0 se a
 * troca deu certo. */
static int ativar_modo_ao_vivo(void)
{
    printf("[init] Modo ao vivo: copiando o sistema para a memória RAM...\n");

    mkdir(PONTO_RAM, 0755);
    if (mount("tmpfs", PONTO_RAM, "tmpfs", 0, "mode=0755") != 0) {
        fprintf(stderr, "[init] aviso: não foi possível montar a memória RAM: %s\n",
                strerror(errno));
        return -1;
    }

    if (copiar_arvore("/", PONTO_RAM, 0) != 0) {
        fprintf(stderr, "[init] aviso: cópia para a RAM incompleta.\n");
        umount(PONTO_RAM);
        return -1;
    }

    mkdir(PONTO_RAM PONTO_IMAGEM, 0755);

    if (chdir(PONTO_RAM) != 0 ||
        syscall(SYS_pivot_root, ".", "imagem") != 0) {
        fprintf(stderr, "[init] aviso: não foi possível usar a RAM como raiz: %s\n",
                strerror(errno));
        chdir("/");
        umount(PONTO_RAM);
        return -1;
    }

    chdir("/");

    /* Garantia extra: a imagem original nunca é gravada. */
    struct statvfs vfs;
    if (statvfs(PONTO_IMAGEM, &vfs) != 0 || !(vfs.f_flag & ST_RDONLY)) {
        if (mount(NULL, PONTO_IMAGEM, NULL, MS_REMOUNT | MS_RDONLY, NULL) != 0)
            fprintf(stderr, "[init] aviso: imagem não pôde ser remontada somente leitura: %s\n",
                    strerror(errno));
    }

    /* As montagens de /dis e /info ficaram na raiz antiga; monta de novo
     * dentro da raiz em RAM. */
    mkdir("/dis", 0755);
    mkdir("/info", 0755);
    mkdir("/dev", 0755);
    montar("devtmpfs", "/dis", "devtmpfs");
    montar("proc", "/info", "proc");

    printf("[init] Sistema em execução na RAM: as alterações são perdidas ao reiniciar.\n");
    return 0;
}

/* Roda do mouse no console de texto: o auxiliar injeta Shift+Page Up/Down
 * no console de vídeo (o sergra, quando ativo, trata a roda sozinho).
 * Implementado em rodamouse.c, dentro do próprio iniciar (PID 1). */
int rodamouse_executar(void);

static void iniciar_rodamouse(void)
{
    pid_t pid = fork();

    if (pid == 0)
        _exit(rodamouse_executar());
}

static void preparar_diretorios(void)
{
    mkdir("/dis", 0755);
    mkdir("/info", 0555);
}

/* O kernel monta o devtmpfs em /dev antes de executar o init (o caminho é
 * fixo no kernel). Movemos essa montagem para /dis, para o sistema em
 * execução usar apenas nomes em português. O diretório /dev permanece
 * vazio: ele é exigido pelo kernel no próximo boot. */
static void mover_devtmpfs(void)
{
    if (mount("/dev", "/dis", NULL, MS_MOVE, NULL) != 0)
        montar("devtmpfs", "/dis", "devtmpfs");
}

static void preparar_sistemas_de_arquivos(void)
{
    printf("[init] Montando /dis e /info...\n");

    preparar_diretorios();
    mover_devtmpfs();
    montar("proc", "/info", "proc");

    if (!disco_sistema_ao_vivo()) {
        /* Sistema instalado: a raiz é uma partição e as alterações são
         * gravadas nela. O BoIniciar inicia a raiz somente leitura. */
        if (mount(NULL, "/", NULL, MS_REMOUNT, NULL) != 0)
            fprintf(stderr, "[init] aviso: não foi possível liberar a escrita na raiz: %s\n",
                    strerror(errno));
        printf("[init] Modo instalado: as alterações são salvas no disco.\n");
    } else if (ativar_modo_ao_vivo() != 0) {
        /* Sem RAM suficiente: continua na imagem, somente leitura. */
        fprintf(stderr, "[init] aviso: continuando direto da imagem, sem gravar no disco.\n");
    }

    /* Área pessoal do usuário, independente do sistema: nenhum pacote do
     * bop contém /usuario, então as atualizações nunca a substituem.
     * 0700: só o dono entra. */
    if (mkdir("/usuario", 0700) != 0 && errno != EEXIST)
        fprintf(stderr, "[init] aviso: não foi possível criar /usuario: %s\n",
                strerror(errno));

    /* No modo ao vivo o tmpfs de /memoria vira a raiz e o nome /memoria
     * some; o sergra usa /memoria/sergra-comando para receber pedidos
     * das janelas. */
    if (mkdir("/memoria", 0755) != 0 && errno != EEXIST)
        fprintf(stderr, "[init] aviso: não foi possível criar /memoria: %s\n",
                strerror(errno));

    /* O ptmx (/dis/ptmx) procura a instância do devpts em /dis/pts:
     * é lá que os pseudo-terminais das janelas do sergra são criados. */
    mkdir("/dis/pts", 0755);
    montar("devpts", "/dis/pts", "devpts");
}

/* Abre um shell em um terminal. Retorna o PID do filho (ou -1). */
static pid_t iniciar_terminal(struct Terminal *terminal)
{
    pid_t pid = fork();

    if (pid < 0)
        return -1;

    if (pid == 0) {
        /* Filho: nova sessão, o terminal vira o terminal de controle. */
        setsid();

        int fd = open(terminal->caminho, O_RDWR);
        if (fd < 0)
            _exit(1);

        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > STDERR_FILENO)
            close(fd);

        /* Descarta teclas digitadas antes do shell iniciar: o teclado só
         * deve responder dentro do bolsh. */
        tcflush(STDIN_FILENO, TCIFLUSH);

        /* O shell roda em espaço de usuário: o kernel só o vê como um
         * processo ELF comum, iniciado pela chamada de sistema execve. */
        execl(SHELL_PADRAO, "bolsh", (char *)NULL);
        fprintf(stderr, "[init] erro: não foi possível iniciar %s: %s\n",
                SHELL_PADRAO, strerror(errno));
        _exit(127);
    }

    terminal->pid = pid;
    return pid;
}

static int iniciar_todos_os_terminais(void)
{
    int iniciados = 0;

    for (size_t i = 0; i < TOTAL_TERMINAIS; i++) {
        if (iniciar_terminal(&terminais[i]) > 0)
            iniciados++;
        else
            terminais[i].pid = 0;
    }

    return iniciados;
}

/* Única mensagem visível do boot: o kernel já é silencioso com "quiet"
 * (só erros aparecem) e o init mostra esta linha até o shell abrir.
 * A escrita vai direto no console de vídeo: a saída padrão do init é o
 * console serial (console=ttyS0 é o último da linha de comando). */
static void exibir_configuracao(void)
{
    static const char texto[] = "Configurando o 7.3.9-BoLinux\n";
    int tela = open("/dev/tty0", O_WRONLY | O_NOCTTY);

    if (tela >= 0) {
        ssize_t escrito = write(tela, texto, sizeof texto - 1);
        (void)escrito;
        close(tela);
    }

    printf("%s", texto);
    fflush(stdout);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    /* As bibliotecas do sistema ficam em /bib; o carregador dinâmico
     * precisa do caminho no ambiente para dependências em cadeia
     * (ex.: libssl.bib -> libcrypto.bib -> libz.bib). */
    setenv("LD_LIBRARY_PATH", "/bib", 1);

    /* O init não deve ser interrompido pelos sinais do terminal. */
    signal(SIGINT, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);

    if (sethostname(BOLINUX_NOME, strlen(BOLINUX_NOME)) != 0)
        fprintf(stderr, "[init] aviso: não foi possível definir o nome da máquina: %s\n",
                strerror(errno));

    exibir_configuracao();
    preparar_sistemas_de_arquivos();
    iniciar_rodamouse();

    printf("[init] Abrindo terminais interativos...\n");

    if (iniciar_todos_os_terminais() == 0) {
        /* Nenhum terminal disponível: usa o console herdado do kernel. */
        printf("[init] Nenhum terminal dedicado disponível; usando o console atual.\n");
        pid_t pid = fork();
        if (pid == 0) {
            execl(SHELL_PADRAO, "bolsh", (char *)NULL);
            _exit(127);
        }
        if (pid < 0)
            printf("[init] erro fatal: não foi possível iniciar o shell: %s\n",
                   strerror(errno));
    }

    /* Laço principal: recolhe filhos e reabre o terminal correspondente. */
    for (;;) {
        pid_t encerrado = wait(NULL);

        if (encerrado < 0) {
            if (errno == EINTR)
                continue;
            /* Sem filhos: aguarda para não consumir CPU. */
            pausar(1000);
            continue;
        }

        for (size_t i = 0; i < TOTAL_TERMINAIS; i++) {
            if (terminais[i].pid == encerrado) {
                terminais[i].pid = 0;
                pausar(300); /* evita reabertura frenética em caso de erro */
                iniciar_terminal(&terminais[i]);
                break;
            }
        }
    }

    return 0;
}
