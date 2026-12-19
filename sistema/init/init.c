/* BoLinux - processo init (PID 1).
 *
 * Responsabilidades desta primeira versão:
 *   - montar os sistemas de arquivos virtuais (/dis e /info);
 *   - definir o nome da máquina;
 *   - exibir a identificação da distribuição;
 *   - abrir um terminal interativo (bolsh) nos consoles disponíveis;
 *   - recolher processos encerrados e reabrir o terminal (como um getty).
 *
 * O bolsh é um programa de espaço de usuário totalmente separado do
 * kernel: o init apenas o inicia com execve (chamada de sistema). O
 * kernel não contém nem conhece o shell.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "versao.h"

#define SHELL_PADRAO "/programas/bolsh"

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

static void exibir_identificacao(void)
{
    printf("\n");
    printf("==================================================\n");
    printf("   %s\n", bolinux_identidade());
    printf("   Distribuição Linux independente\n");
    printf("==================================================\n");
    printf("[init] Sistema inicializado. Bem-vindo!\n\n");
    fflush(stdout);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    /* O init não deve ser interrompido pelos sinais do terminal. */
    signal(SIGINT, SIG_IGN);
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);

    if (sethostname(BOLINUX_NOME, strlen(BOLINUX_NOME)) != 0)
        fprintf(stderr, "[init] aviso: não foi possível definir o nome da máquina: %s\n",
                strerror(errno));

    exibir_identificacao();
    preparar_sistemas_de_arquivos();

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
