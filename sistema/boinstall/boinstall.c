/* BoLinux - boinstall: instalador do sistema no disco.
 *
 * Interface de terminal no estilo do archinstall: menu principal com as
 * opções à esquerda e a configuração à direita, confirmação antes de
 * qualquer escrita e modo automático para testes (--automatico <disco>).
 */
#define _GNU_SOURCE
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <unistd.h>

#include "disco.h"
#include "instalar.h"
#include "menu.h"
#include "versao.h"

#define INICIO_PARTICAO 2048u   /* 1 MiB */
#define SETORES_ESP     32768u  /* ESP de 16 MiB: FAT com o BoIniciar.efi */
#define SETORES_GPT     34u     /* GPT de reserva no fim do disco */
#define MAXIMO_KERNELS  16

typedef struct {
    int disco_configurado;
    char disco_caminho[64];
    char disco_nome[32];
    unsigned long long disco_tamanho;
    unsigned int setores;

    int gerenciador_configurado;
    char gerenciador[32];

    int kernel_configurado;
    char kernel[64];
} EstadoConfiguracao;

static void formatar_tamanho(unsigned long long bytes, char *saida, size_t tamanho)
{
    unsigned long long mib = bytes / (1024 * 1024);

    if (mib >= 1024)
        snprintf(saida, tamanho, "%.1f GiB", (double)mib / 1024.0);
    else
        snprintf(saida, tamanho, "%llu MiB", mib);
}

/* ------------------------- Configuração de disco ------------------------ */

static int submenu_disco(EstadoConfiguracao *estado)
{
    Disco discos[MAX_DISCOS];
    int total = discos_listar(discos, MAX_DISCOS);

    if (total <= 0) {
        tela_aviso("Instalar", "Configuração de disco",
                   "Nenhum disco disponível.\n"
                   "Conecte um disco de destino e reinicie o sistema.");
        return 0;
    }

    ItemMenu itens[MAX_DISCOS + 1];
    char rotulos[MAX_DISCOS][32];
    char detalhes[MAX_DISCOS][32];

    for (int i = 0; i < total; i++) {
        snprintf(rotulos[i], sizeof rotulos[i], "%.31s", discos[i].nome);
        formatar_tamanho(discos[i].tamanho, detalhes[i], sizeof detalhes[i]);
        itens[i].rotulo = rotulos[i];
        itens[i].detalhe = detalhes[i];
    }
    itens[total].rotulo = "Voltar";
    itens[total].detalhe = NULL;

    int escolha = menu_escolher("Instalar", "Configuração de disco - disco de destino",
                                itens, total + 1);
    if (escolha < 0 || escolha == total)
        return 0;

    Disco *disco = &discos[escolha];

    if (disco_montado(disco->caminho)) {
        tela_aviso("Instalar", disco->nome,
                   "Este disco tem partições montadas em uso.\n"
                   "Desmonte-as antes de instalar.");
        return 0;
    }

    /* A primeira partição (ESP, 16 MiB) é reservada para o bootloader; o
     * restante é dividido entre as opções de tamanho do sistema. */
    unsigned long long setores_disponiveis =
        disco->tamanho / 512 - INICIO_PARTICAO - SETORES_ESP - SETORES_GPT;

    static const unsigned int opcoes_mib[] = { 64, 128, 256, 512 };
    enum { MAXIMO_OPCOES = 6 };

    ItemMenu tamanhos[MAXIMO_OPCOES];
    char rotulos_tamanho[MAXIMO_OPCOES][64];
    char detalhes_tamanho[MAXIMO_OPCOES][32];
    unsigned int setores_opcao[MAXIMO_OPCOES];
    int total_tamanhos = 0;

    snprintf(rotulos_tamanho[total_tamanhos], sizeof rotulos_tamanho[0], "Todo o disco");
    formatar_tamanho(setores_disponiveis * 512,
                     detalhes_tamanho[total_tamanhos],
                     sizeof detalhes_tamanho[0]);
    setores_opcao[total_tamanhos] = (unsigned int)setores_disponiveis;
    tamanhos[total_tamanhos].rotulo = rotulos_tamanho[total_tamanhos];
    tamanhos[total_tamanhos].detalhe = detalhes_tamanho[total_tamanhos];
    total_tamanhos++;

    for (size_t i = 0; i < sizeof opcoes_mib / sizeof opcoes_mib[0]; i++) {
        unsigned long long setores = (unsigned long long)opcoes_mib[i] * 2048;
        if (setores >= setores_disponiveis)
            continue;

        snprintf(rotulos_tamanho[total_tamanhos], sizeof rotulos_tamanho[0],
                 "Partição de %u MiB", opcoes_mib[i]);
        detalhes_tamanho[total_tamanhos][0] = '\0';
        setores_opcao[total_tamanhos] = (unsigned int)setores;
        tamanhos[total_tamanhos].rotulo = rotulos_tamanho[total_tamanhos];
        tamanhos[total_tamanhos].detalhe = NULL;
        total_tamanhos++;
    }

    tamanhos[total_tamanhos].rotulo = "Voltar";
    tamanhos[total_tamanhos].detalhe = NULL;

    int escolha_tamanho = menu_escolher("Instalar", "Tamanho da partição",
                                        tamanhos, total_tamanhos + 1);
    if (escolha_tamanho < 0 || escolha_tamanho == total_tamanhos)
        return 0;

    estado->disco_configurado = 1;
    snprintf(estado->disco_caminho, sizeof estado->disco_caminho, "%s", disco->caminho);
    snprintf(estado->disco_nome, sizeof estado->disco_nome, "%s", disco->nome);
    estado->disco_tamanho = disco->tamanho;
    estado->setores = setores_opcao[escolha_tamanho];

    return 1;
}

/* -------------------- Gerenciador de inicialização ---------------------- */

static int submenu_gerenciador(EstadoConfiguracao *estado)
{
    ItemMenu itens[] = {
        { "BoIniciar (UEFI)", "gerenciador de inicialização do BoLinux" },
        { "Voltar", NULL },
    };

    int escolha = menu_escolher("Instalar", "Gerenciador de inicialização", itens, 2);
    if (escolha != 0)
        return 0;

    estado->gerenciador_configurado = 1;
    snprintf(estado->gerenciador, sizeof estado->gerenciador, "BoIniciar (UEFI)");
    return 1;
}

/* ------------------------------- Kernel --------------------------------- */

static int submenu_kernel(EstadoConfiguracao *estado)
{
    DIR *diretorio = opendir("/inicio");
    if (diretorio == NULL) {
        tela_aviso("Instalar", "Kernel",
                   "Não foi possível abrir /inicio para procurar kernels.");
        return 0;
    }

    char nomes[MAXIMO_KERNELS][64];
    int total = 0;

    struct dirent *entrada;
    while (total < MAXIMO_KERNELS && (entrada = readdir(diretorio)) != NULL) {
        char caminho[128];
        struct stat info;

        snprintf(caminho, sizeof caminho, "/inicio/%.100s", entrada->d_name);
        if (stat(caminho, &info) != 0 || !S_ISREG(info.st_mode))
            continue;

        /* Só kernels: o diretório também guarda o bootloader e a
         * configuração do menu. */
        if (strstr(entrada->d_name, "vmlinuz") == NULL &&
            strstr(entrada->d_name, "bzImage") == NULL &&
            strstr(entrada->d_name, "kernel") == NULL)
            continue;

        snprintf(nomes[total], sizeof nomes[total], "%.63s", entrada->d_name);
        total++;
    }
    closedir(diretorio);

    if (total == 0) {
        tela_aviso("Instalar", "Kernel",
                   "Nenhum kernel encontrado em /inicio.");
        return 0;
    }

    ItemMenu itens[MAXIMO_KERNELS + 1];
    for (int i = 0; i < total; i++) {
        itens[i].rotulo = nomes[i];
        itens[i].detalhe = "kernel existente";
    }
    itens[total].rotulo = "Voltar";
    itens[total].detalhe = NULL;

    int escolha = menu_escolher("Instalar", "Kernel - selecione o kernel existente",
                                itens, total + 1);
    if (escolha < 0 || escolha == total)
        return 0;

    estado->kernel_configurado = 1;
    snprintf(estado->kernel, sizeof estado->kernel, "/inicio/%s", nomes[escolha]);
    return 1;
}

/* ------------------------------ Instalação ------------------------------ */

static void acao_instalar(EstadoConfiguracao *estado)
{
    const char *pendente = NULL;

    if (!estado->disco_configurado)
        pendente = "Configuração de disco";
    else if (!estado->gerenciador_configurado)
        pendente = "Gerenciador de inicialização";
    else if (!estado->kernel_configurado)
        pendente = "Kernel";

    if (pendente != NULL) {
        char texto[256];
        snprintf(texto, sizeof texto,
                 "Antes de instalar, configure: %s.\n\n"
                 "Use as opções do menu principal.", pendente);
        tela_aviso("Instalar", "Configuração incompleta", texto);
        return;
    }

    char resumo[1024];
    snprintf(resumo, sizeof resumo,
             "Resumo da instalação:\n\n"
             "  Disco:         %s (%llu MiB)\n"
             "  ESP (UEFI):    16 MiB (BoIniciar.efi)\n"
             "  Sistema:       %u MiB, início em 17 MiB\n"
             "                 (volume UltraFS)\n"
             "  Inicialização: %s\n"
             "  Kernel:        %s\n\n"
             "ATENÇÃO: todos os dados do disco serão PERDIDOS.\n"
             "Confirma a instalação?",
             estado->disco_nome,
             estado->disco_tamanho / (1024 * 1024),
             estado->setores / 2048,
             estado->gerenciador,
             estado->kernel);

    if (!tela_confirmar("Instalar", "Revisão da instalação", resumo))
        return;

    ConfiguracaoInstalacao configuracao = {
        estado->disco_caminho,
        INICIO_PARTICAO,
        SETORES_ESP,
        INICIO_PARTICAO + SETORES_ESP,
        estado->setores,
    };

    if (instalar_executar(&configuracao, 1) != 0) {
        tela_aviso("Instalar", "Falha na instalação",
                   "A instalação não foi concluída.\n"
                   "Confira as mensagens exibidas na tela.");
        return;
    }

    if (tela_confirmar("Instalar", "Concluído",
                       "BoLinux instalado com sucesso!\n\nReiniciar agora?")) {
        tela_encerrar();
        sync();
        reboot(RB_AUTOBOOT);
    }
}

/* ---------------------------- Menu principal ---------------------------- */

static void modo_interativo(void)
{
    EstadoConfiguracao estado;
    memset(&estado, 0, sizeof estado);

    int selecionado = 0;

    tela_iniciar();

    for (;;) {
        char rotulo_disco[64];
        char rotulo_gerenciador[64];
        char rotulo_kernel[64];

        snprintf(rotulo_disco, sizeof rotulo_disco, "[%c] Configuração de disco",
                 estado.disco_configurado ? 'x' : ' ');
        snprintf(rotulo_gerenciador, sizeof rotulo_gerenciador,
                 "[%c] Gerenciador de inicialização",
                 estado.gerenciador_configurado ? 'x' : ' ');
        snprintf(rotulo_kernel, sizeof rotulo_kernel, "[%c] Kernel",
                 estado.kernel_configurado ? 'x' : ' ');

        char detalhe_disco[512];
        if (estado.disco_configurado) {
            snprintf(detalhe_disco, sizeof detalhe_disco,
                     "Disco: %s (%llu MiB)\n"
                     "ESP (UEFI): 16 MiB\n"
                     "Sistema: %u MiB (UltraFS)\n\n"
                     "Enter para alterar.",
                     estado.disco_nome,
                     estado.disco_tamanho / (1024 * 1024),
                     estado.setores / 2048);
        } else {
            snprintf(detalhe_disco, sizeof detalhe_disco,
                     "Nenhum disco escolhido.\n\n"
                     "Escolha o disco onde o BoLinux será instalado.");
        }

        char detalhe_gerenciador[256];
        if (estado.gerenciador_configurado) {
            snprintf(detalhe_gerenciador, sizeof detalhe_gerenciador,
                     "Selecionado: %s\n\nEnter para alterar.", estado.gerenciador);
        } else {
            snprintf(detalhe_gerenciador, sizeof detalhe_gerenciador,
                     "Nenhum gerenciador escolhido.\n\n"
                     "O BoLinux usa o BoIniciar (UEFI).");
        }

        char detalhe_kernel[256];
        if (estado.kernel_configurado) {
            snprintf(detalhe_kernel, sizeof detalhe_kernel,
                     "Selecionado: %s\n\nEnter para alterar.", estado.kernel);
        } else {
            snprintf(detalhe_kernel, sizeof detalhe_kernel,
                     "Nenhum kernel escolhido.\n\n"
                     "Escolha um kernel existente em /inicio.");
        }

        char detalhe_instalar[512];
        if (estado.disco_configurado && estado.gerenciador_configurado &&
            estado.kernel_configurado) {
            snprintf(detalhe_instalar, sizeof detalhe_instalar,
                     "Disco: %s\nGerenciador: %s\nKernel: %s\n\n"
                     "Enter para revisar e instalar.",
                     estado.disco_nome, estado.gerenciador, estado.kernel);
        } else {
            snprintf(detalhe_instalar, sizeof detalhe_instalar,
                     "Ainda faltam configurações.\n\n"
                     "Configure as opções acima antes de instalar.");
        }

        ItemMenu itens[] = {
            { rotulo_disco, detalhe_disco },
            { rotulo_gerenciador, detalhe_gerenciador },
            { rotulo_kernel, detalhe_kernel },
            { "Instalar", detalhe_instalar },
            { "Sair", "Encerra o instalador." },
        };

        int escolha = menu_painel(NULL, "Menu principal", itens, 5, selecionado);
        if (escolha < 0 || escolha == 4)
            break;

        selecionado = escolha;

        switch (escolha) {
        case 0:
            submenu_disco(&estado);
            break;
        case 1:
            submenu_gerenciador(&estado);
            break;
        case 2:
            submenu_kernel(&estado);
            break;
        case 3:
            acao_instalar(&estado);
            break;
        default:
            break;
        }
    }

    tela_encerrar();
}

/* --------------------------- Modo automático ---------------------------- */
static int modo_automatico(const char *alvo)
{
    const char *base = disco_nome_base(alvo);
    char caminho[64];

    snprintf(caminho, sizeof caminho, "/dis/%s", base);

    unsigned long long tamanho = disco_tamanho(caminho);
    if (tamanho == 0) {
        fprintf(stderr, "boinstall: disco não encontrado: %s\n", caminho);
        return 1;
    }

    unsigned long long setores =
        tamanho / 512 - INICIO_PARTICAO - SETORES_ESP - SETORES_GPT;
    if (setores > 0xFFFFFFFFull)
        setores = 0xFFFFFFFFull;

    ConfiguracaoInstalacao configuracao = {
        caminho,
        INICIO_PARTICAO,
        SETORES_ESP,
        INICIO_PARTICAO + SETORES_ESP,
        (unsigned int)setores,
    };

    printf("boinstall: instalação automática em %s (%llu MiB)\n",
           caminho, tamanho / (1024 * 1024));

    return instalar_executar(&configuracao, 0) == 0 ? 0 : 1;
}

static void exibir_uso(void)
{
    printf("Uso: boinstall [--automatico <disco>]\n\n");
    printf("  --automatico <disco>  Instala sem menus (ex.: /dev/sdb).\n");
    printf("  --ajuda               Mostra esta ajuda.\n\n");
    printf("Sem argumentos, abre a interface interativa.\n");
}

int main(int argc, char **argv)
{
    const char *automatico = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--automatico") == 0 && i + 1 < argc) {
            automatico = argv[++i];
        } else if (strcmp(argv[i], "--ajuda") == 0 || strcmp(argv[i], "--help") == 0) {
            exibir_uso();
            return 0;
        } else {
            fprintf(stderr, "boinstall: argumento inválido: %s\n", argv[i]);
            exibir_uso();
            return 2;
        }
    }

    if (!disco_sistema_ao_vivo()) {
        printf("boinstall: este instalador só funciona no sistema ao vivo (BoLinux.img).\n");
        printf("O BoLinux já está instalado neste disco.\n");
        return 1;
    }

    if (automatico != NULL)
        return modo_automatico(automatico);

    modo_interativo();
    return 0;
}
