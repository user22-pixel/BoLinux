/* BoIniciar - definições mínimas da interface UEFI.
 *
 * Escrito do zero para o BoLinux: contém apenas os tipos, protocolos e
 * serviços usados pelo bootloader. Nenhum código de outro bootloader é
 * usado; as assinaturas seguem a especificação UEFI 2.x.
 *
 * Convenções:
 *  - x86-64: as chamadas de firmware usam a ABI da Microsoft (ms_abi).
 *  - UINTN tem 64 bits.
 */
#ifndef BOINICIAR_EFI_H
#define BOINICIAR_EFI_H

#include <stdint.h>
#include <stddef.h>

/* -------------------------------------------------------------------------
 * Tipos básicos
 * ------------------------------------------------------------------------- */
typedef uint8_t   UINT8;
typedef uint16_t  UINT16;
typedef uint32_t  UINT32;
typedef uint64_t  UINT64;
typedef int8_t    INT8;
typedef int16_t   INT16;
typedef int32_t   INT32;
typedef int64_t   INT64;
typedef uint8_t   BOOLEAN;
typedef uint16_t  CHAR16;
typedef uint64_t  UINTN;
typedef int64_t   INTN;
typedef uint64_t  EFI_STATUS;
typedef uint64_t  EFI_PHYSICAL_ADDRESS;
typedef uint64_t  EFI_VIRTUAL_ADDRESS;
typedef uint64_t  EFI_TPL;
typedef void     *EFI_HANDLE;
typedef void     *EFI_EVENT;
typedef void     *EFI_MAC_ADDRESS;

#define EFIAPI __attribute__((ms_abi))

#define TRUE  ((BOOLEAN)1)
#define FALSE ((BOOLEAN)0)

#define NULL_HANDLE ((EFI_HANDLE)0)

/* Códigos de retorno */
#define EFI_SUCCESS              0ULL
#define EFI_LOAD_ERROR           (1ULL | (1ULL << 63))
#define EFI_INVALID_PARAMETER    (2ULL | (1ULL << 63))
#define EFI_UNSUPPORTED          (3ULL | (1ULL << 63))
#define EFI_BAD_BUFFER_SIZE      (4ULL | (1ULL << 63))
#define EFI_BUFFER_TOO_SMALL     (5ULL | (1ULL << 63))
#define EFI_NOT_READY            (6ULL | (1ULL << 63))
#define EFI_DEVICE_ERROR         (7ULL | (1ULL << 63))
#define EFI_WRITE_PROTECTED      (8ULL | (1ULL << 63))
#define EFI_OUT_OF_RESOURCES     (9ULL | (1ULL << 63))
#define EFI_NOT_FOUND           (14ULL | (1ULL << 63))
#define EFI_TIMEOUT             (18ULL | (1ULL << 63))
#define EFI_ABORTED             (21ULL | (1ULL << 63))

static inline int efi_sucesso(EFI_STATUS s) { return (s & (1ULL << 63)) == 0; }

typedef struct {
    UINT32 Dados1;
    UINT16 Dados2;
    UINT16 Dados3;
    UINT8  Dados4[8];
} EFI_GUID;

#define EFI_GUID_INICIALIZAR(d1, d2, d3, d4, d5, d6, d7, d8, d9, d10, d11) \
    { d1, d2, d3, { d4, d5, d6, d7, d8, d9, d10, d11 } }

typedef struct {
    UINT64 Assinatura;
    UINT32 Revisao;
    UINT32 TamanhoCabecalho;
    UINT32 Crc32;
    UINT32 Reservado;
} EFI_TABLE_HEADER;

/* -------------------------------------------------------------------------
 * Protocolos e serviços declarados adiante
 * ------------------------------------------------------------------------- */
typedef struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL  EFI_SIMPLE_TEXT_INPUT_PROTOCOL;
typedef struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;
typedef struct EFI_BOOT_SERVICES               EFI_BOOT_SERVICES;
typedef struct EFI_RUNTIME_SERVICES            EFI_RUNTIME_SERVICES;
typedef struct EFI_LOADED_IMAGE_PROTOCOL       EFI_LOADED_IMAGE_PROTOCOL;
typedef struct EFI_BLOCK_IO_PROTOCOL           EFI_BLOCK_IO_PROTOCOL;
typedef struct EFI_GRAPHICS_OUTPUT_PROTOCOL    EFI_GRAPHICS_OUTPUT_PROTOCOL;

/* Tipos de alocação de memória (EfiLoaderData = 2) */
typedef enum {
    EfiReservedMemoryType = 0,
    EfiLoaderCode,
    EfiLoaderData,
    EfiBootServicesCode,
    EfiBootServicesData,
    EfiRuntimeServicesCode,
    EfiRuntimeServicesData,
    EfiConventionalMemory,
    EfiUnusableMemory,
    EfiACPIReclaimMemory,
    EfiACPIMemoryNVS,
    EfiMemoryMappedIO,
    EfiMemoryMappedIOPortSpace,
    EfiPalCode,
    EfiPersistentMemory,
    EfiMaxMemoryType
} EFI_MEMORY_TYPE;

typedef enum {
    AllocateAnyPages = 0,
    AllocateMaxAddress,
    AllocateAddress
} EFI_ALLOCATE_TYPE;

/* -------------------------------------------------------------------------
 * Tabela do sistema
 * ------------------------------------------------------------------------- */
typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FabricanteFirmware;
    UINT32 RevisaoFirmware;
    EFI_HANDLE ConsoleInHandle;
    EFI_SIMPLE_TEXT_INPUT_PROTOCOL *ConIn;
    EFI_HANDLE ConsoleOutHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;
    EFI_HANDLE ErrorHandle;
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;
    EFI_RUNTIME_SERVICES *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
} EFI_SYSTEM_TABLE;

/* -------------------------------------------------------------------------
 * Serviços de boot
 * ------------------------------------------------------------------------- */
#define EVT_TIMER        0x80000000u
#define EVT_NOTIFY_WAIT  0x00000100u
#define TPL_APPLICATION  4

typedef enum { TimerCancel = 0, TimerPeriodic = 1, TimerRelative = 2 } EFI_TIMER_DELAY;

typedef enum {
    AllHandles = 0,
    ByRegisterNotify,
    ByProtocol
} EFI_LOCATE_SEARCH_TYPE;

struct EFI_BOOT_SERVICES {
    EFI_TABLE_HEADER Hdr;

    EFI_TPL     (EFIAPI *RaiseTPL)(EFI_TPL Novo);
    void        (EFIAPI *RestoreTPL)(EFI_TPL Antigo);

    EFI_STATUS  (EFIAPI *AllocatePages)(EFI_ALLOCATE_TYPE Tipo,
                                       EFI_MEMORY_TYPE TipoMemoria,
                                       UINTN Paginas,
                                       EFI_PHYSICAL_ADDRESS *Memoria);
    EFI_STATUS  (EFIAPI *FreePages)(EFI_PHYSICAL_ADDRESS Memoria, UINTN Paginas);
    EFI_STATUS  (EFIAPI *GetMemoryMap)(UINTN *TamanhoMapa,
                                      void *Mapa,
                                      UINTN *TamanhoChave,
                                      UINTN *TamanhoDescritor,
                                      UINT32 *VersaoDescritor);
    EFI_STATUS  (EFIAPI *AllocatePool)(EFI_MEMORY_TYPE Tipo, UINTN Tamanho,
                                      void **Buffer);
    EFI_STATUS  (EFIAPI *FreePool)(void *Buffer);

    EFI_STATUS  (EFIAPI *CreateEvent)(UINT32 Tipo, EFI_TPL Tpl,
                                     void *Notificar, void *Contexto,
                                     EFI_EVENT *Evento);
    EFI_STATUS  (EFIAPI *SetTimer)(EFI_EVENT Evento, EFI_TIMER_DELAY Tipo,
                                  UINT64 Gatilho);
    EFI_STATUS  (EFIAPI *WaitForEvent)(UINTN Quantidade, EFI_EVENT *Eventos,
                                      UINTN *Indice);
    EFI_STATUS  (EFIAPI *SignalEvent)(EFI_EVENT Evento);
    EFI_STATUS  (EFIAPI *CloseEvent)(EFI_EVENT Evento);
    EFI_STATUS  (EFIAPI *CheckEvent)(EFI_EVENT Evento);

    EFI_STATUS  (EFIAPI *InstallProtocolInterface)(EFI_HANDLE *Handle,
                                                  EFI_GUID *Protocolo,
                                                  UINTN TipoInterface,
                                                  void *Interface);
    EFI_STATUS  (EFIAPI *ReinstallProtocolInterface)(EFI_HANDLE Handle,
                                                    EFI_GUID *Protocolo,
                                                    void *InterfaceAntiga,
                                                    void *InterfaceNova);
    EFI_STATUS  (EFIAPI *UninstallProtocolInterface)(EFI_HANDLE Handle,
                                                    EFI_GUID *Protocolo,
                                                    void *Interface);
    EFI_STATUS  (EFIAPI *HandleProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocolo,
                                        void **Interface);
    void        *Reservado;
    EFI_STATUS  (EFIAPI *RegisterProtocolNotify)(EFI_GUID *Protocolo,
                                                EFI_EVENT Evento,
                                                void **Registro);
    EFI_STATUS  (EFIAPI *LocateHandle)(EFI_LOCATE_SEARCH_TYPE Tipo,
                                      EFI_GUID *Protocolo, void *ChaveBusca,
                                      UINTN *Tamanho, EFI_HANDLE *Handles);
    EFI_STATUS  (EFIAPI *LocateDevicePath)(EFI_GUID *Protocolo,
                                          void **CaminhoDispositivo,
                                          EFI_HANDLE *Handle);
    EFI_STATUS  (EFIAPI *InstallConfigurationTable)(EFI_GUID *Tabela,
                                                   void *TabelaConfig);
    EFI_STATUS  (EFIAPI *LoadImage)(BOOLEAN PoliticaBoot,
                                   EFI_HANDLE ImagemPai,
                                   void *CaminhoDispositivo,
                                   void *BufferOrigem, UINTN TamanhoOrigem,
                                   EFI_HANDLE *Imagem);
    EFI_STATUS  (EFIAPI *StartImage)(EFI_HANDLE Imagem,
                                    UINTN *TamanhoSaida,
                                    CHAR16 **Saida);
    EFI_STATUS  (EFIAPI *Exit)(EFI_HANDLE Imagem, EFI_STATUS Status,
                              UINTN TamanhoDados, CHAR16 *Dados);
    EFI_STATUS  (EFIAPI *UnloadImage)(EFI_HANDLE Imagem);
    EFI_STATUS  (EFIAPI *ExitBootServices)(EFI_HANDLE Imagem, UINTN ChaveMapa);

    UINT64      (EFIAPI *GetNextMonotonicCount)(void);
    EFI_STATUS  (EFIAPI *Stall)(UINTN Microssegundos);
    EFI_STATUS  (EFIAPI *SetWatchdogTimer)(UINTN Segundos, UINT64 Codigo,
                                          UINTN TamanhoDados,
                                          CHAR16 *Dados);
    EFI_STATUS  (EFIAPI *ConnectController)(EFI_HANDLE Handle,
                                           EFI_HANDLE *ListaDrivers,
                                           void *Caminho, BOOLEAN Recursivo);
    EFI_STATUS  (EFIAPI *DisconnectController)(EFI_HANDLE Handle,
                                              EFI_HANDLE Driver,
                                              EFI_HANDLE Filho);
    EFI_STATUS  (EFIAPI *OpenProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocolo,
                                      void **Interface, EFI_HANDLE Agente,
                                      EFI_HANDLE Controlador,
                                      UINT32 Atributos);
    EFI_STATUS  (EFIAPI *CloseProtocol)(EFI_HANDLE Handle, EFI_GUID *Protocolo,
                                       EFI_HANDLE Agente,
                                       EFI_HANDLE Controlador);
    EFI_STATUS  (EFIAPI *OpenProtocolInformation)(EFI_HANDLE Handle,
                                                 EFI_GUID *Protocolo,
                                                 void **Entrada,
                                                 UINTN *Quantidade);
    EFI_STATUS  (EFIAPI *ProtocolsPerHandle)(EFI_HANDLE Handle,
                                            EFI_GUID ***Protocolos,
                                            UINTN *Quantidade);
    EFI_STATUS  (EFIAPI *LocateHandleBuffer)(EFI_LOCATE_SEARCH_TYPE Tipo,
                                            EFI_GUID *Protocolo,
                                            void *ChaveBusca,
                                            UINTN *Quantidade,
                                            EFI_HANDLE **Buffer);
    EFI_STATUS  (EFIAPI *LocateProtocol)(EFI_GUID *Protocolo, void *Registro,
                                        void **Interface);
    EFI_STATUS  (EFIAPI *InstallMultipleProtocolInterfaces)(EFI_HANDLE *Handle,
                                                           ...);
    EFI_STATUS  (EFIAPI *UninstallMultipleProtocolInterfaces)(EFI_HANDLE Handle,
                                                             ...);
    EFI_STATUS  (EFIAPI *CalculateCrc32)(void *Dados, UINTN Tamanho,
                                        UINT32 *Crc);
    void        (EFIAPI *CopyMem)(void *Destino, const void *Origem,
                                 UINTN Tamanho);
    void        (EFIAPI *SetMem)(void *Buffer, UINTN Tamanho, UINT8 Valor);
    EFI_STATUS  (EFIAPI *CreateEventEx)(UINT32 Tipo, EFI_TPL Tpl, void *Notificar,
                                       void *Contexto, const EFI_GUID *Grupo,
                                       EFI_EVENT *Evento);
};

/* -------------------------------------------------------------------------
 * Serviços em tempo de execução
 * ------------------------------------------------------------------------- */
typedef struct {
    UINT16 Ano;
    UINT8  Mes;
    UINT8  Dia;
    UINT8  Hora;
    UINT8  Minuto;
    UINT8  Segundo;
    UINT8  Reservado;
    UINT32 Nanossegundos;
    INT16  FusoHorario;
    UINT8  LuzDoDia;
    UINT8  Reservado2;
} EFI_TIME;

typedef enum { EfiResetCold = 0, EfiResetWarm, EfiResetShutdown, EfiResetPlatformSpecific }
EFI_RESET_TYPE;

struct EFI_RUNTIME_SERVICES {
    EFI_TABLE_HEADER Hdr;
    EFI_STATUS (EFIAPI *GetTime)(EFI_TIME *Tempo, void *Recursos);
    EFI_STATUS (EFIAPI *SetTime)(EFI_TIME *Tempo);
    EFI_STATUS (EFIAPI *GetWakeupTime)(BOOLEAN *Habilitado, BOOLEAN *Pendente,
                                      EFI_TIME *Tempo);
    EFI_STATUS (EFIAPI *SetWakeupTime)(BOOLEAN Habilitar, EFI_TIME *Tempo);
    EFI_STATUS (EFIAPI *SetVirtualAddressMap)(UINTN TamanhoMapa,
                                             UINTN TamanhoDescritor,
                                             UINT32 VersaoDescritor,
                                             void *MapaVirtual);
    EFI_STATUS (EFIAPI *ConvertPointer)(UINTN Opcoes, void **Endereco);
    EFI_STATUS (EFIAPI *GetVariable)(CHAR16 *Nome, EFI_GUID *Vendedor,
                                    UINT32 *Atributos, UINTN *Tamanho,
                                    void *Dados);
    EFI_STATUS (EFIAPI *GetNextVariableName)(UINTN *Tamanho, CHAR16 *Nome,
                                            EFI_GUID *Vendedor);
    EFI_STATUS (EFIAPI *SetVariable)(CHAR16 *Nome, EFI_GUID *Vendedor,
                                    UINT32 Atributos, UINTN Tamanho,
                                    void *Dados);
    EFI_STATUS (EFIAPI *GetNextHighMonotonicCount)(UINT32 *Alto);
    void       (EFIAPI *ResetSystem)(EFI_RESET_TYPE Tipo, EFI_STATUS Status,
                                    UINTN TamanhoDados, void *Dados);
    EFI_STATUS (EFIAPI *UpdateCapsule)(void **CabecalhosCapsula,
                                      UINTN NumeroCapsulas,
                                      EFI_PHYSICAL_ADDRESS EnderecoBloco);
    EFI_STATUS (EFIAPI *QueryCapsuleCapabilities)(void **CabecalhosCapsula,
                                                 UINTN NumeroCapsulas,
                                                 UINT64 *TamanhoMaximo,
                                                 UINT32 *TipoReset);
    EFI_STATUS (EFIAPI *QueryVariableInfo)(UINT32 Atributos,
                                          UINT64 *TamanhoMaximoVariavel,
                                          UINT64 *TamanhoMaximoArmazenamento,
                                          UINT64 *TamanhoRestante);
};

/* -------------------------------------------------------------------------
 * Console de texto
 * ------------------------------------------------------------------------- */
typedef struct {
    INT32 Coluna;
    INT32 Linha;
} EFI_SIMPLE_TEXT_OUTPUT_MODE;

struct EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                              BOOLEAN Verificar);
    EFI_STATUS (EFIAPI *OutputString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                     CHAR16 *Texto);
    EFI_STATUS (EFIAPI *TestString)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                   CHAR16 *Texto);
    EFI_STATUS (EFIAPI *QueryMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                  UINTN Modo, UINTN *Colunas, UINTN *Linhas);
    EFI_STATUS (EFIAPI *SetMode)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                UINTN Modo);
    EFI_STATUS (EFIAPI *SetAttribute)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                     UINTN Atributo);
    EFI_STATUS (EFIAPI *ClearScreen)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This);
    EFI_STATUS (EFIAPI *SetCursorPosition)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                          UINTN Coluna, UINTN Linha);
    EFI_STATUS (EFIAPI *EnableCursor)(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
                                     BOOLEAN Visivel);
    EFI_SIMPLE_TEXT_OUTPUT_MODE *Mode;
};

typedef struct {
    UINT16 ScanCode;
    CHAR16 UnicodeChar;
} EFI_INPUT_KEY;

struct EFI_SIMPLE_TEXT_INPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *Reset)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
                              BOOLEAN Estender);
    EFI_STATUS (EFIAPI *ReadKeyStroke)(EFI_SIMPLE_TEXT_INPUT_PROTOCOL *This,
                                      EFI_INPUT_KEY *Tecla);
    EFI_EVENT WaitForKey;
};

/* -------------------------------------------------------------------------
 * Imagem carregada
 * ------------------------------------------------------------------------- */
struct EFI_LOADED_IMAGE_PROTOCOL {
    UINT32 Revisao;
    EFI_HANDLE HandlePai;
    EFI_SYSTEM_TABLE *TabelaSistema;
    EFI_HANDLE HandleDispositivo;
    void *CaminhoArquivo;
    void *Reservado;
    UINT32 TamanhoOpcoesCarga;
    void *OpcoesCarga;
    void *BaseImagem;
    UINT64 TamanhoImagem;
    EFI_MEMORY_TYPE TipoCodigo;
    EFI_MEMORY_TYPE TipoDados;
    EFI_STATUS (EFIAPI *Descarregar)(EFI_HANDLE Imagem);
};

/* -------------------------------------------------------------------------
 * Bloco de I/O (leitura de setores de um disco ou partição)
 * ------------------------------------------------------------------------- */
typedef struct {
    UINT32  MediaId;
    BOOLEAN Removivel;
    BOOLEAN Presente;
    BOOLEAN ParticaoLogica;
    BOOLEAN SomenteLeitura;
    BOOLEAN CacheDeEscrita;
    UINT32  TamanhoBloco;    /* tamanho de um bloco lógico, em bytes */
    UINT32  AlinhamentoIo;
    UINT64  UltimoBloco;     /* índice do último bloco */
    UINT32  LbaAlinhadoMinimo;
    UINT32  BlocosLogicosPorFisico;
    UINT32  GranularidadeTransferenciaOtima;
} EFI_BLOCK_IO_MEDIA;

struct EFI_BLOCK_IO_PROTOCOL {
    UINT64 Revisao;
    EFI_BLOCK_IO_MEDIA *Media;
    EFI_STATUS (EFIAPI *Reset)(EFI_BLOCK_IO_PROTOCOL *This, BOOLEAN Verificar);
    EFI_STATUS (EFIAPI *ReadBlocks)(EFI_BLOCK_IO_PROTOCOL *This, UINT32 IdMidia,
                                   UINT64 Lba, UINTN TamanhoBuffer,
                                   void *Buffer);
    EFI_STATUS (EFIAPI *WriteBlocks)(EFI_BLOCK_IO_PROTOCOL *This, UINT32 IdMidia,
                                    UINT64 Lba, UINTN TamanhoBuffer,
                                    void *Buffer);
    EFI_STATUS (EFIAPI *FlushBlocks)(EFI_BLOCK_IO_PROTOCOL *This);
};

/* -------------------------------------------------------------------------
 * Caminho de dispositivo (device path)
 * ------------------------------------------------------------------------- */
typedef struct {
    UINT8 Tipo;
    UINT8 Subtipo;
    UINT8 Comprimento[2];
} EFI_DEVICE_PATH_PROTOCOL;

#define CAMINHO_DISPOSITIVO_MIDIA     4
#define CAMINHO_MIDIA_DISCO_RIGIDO    1
#define CAMINHO_DISPOSITIVO_FIM       0x7F
#define CAMINHO_FIM_SUBTIPO          0xFF

/* Nó "disco rígido" do caminho de dispositivo: identifica a partição em que
 * o firmware encontrou um volume (comprimento fixo de 42 bytes). O campo
 * Assinatura guarda o GUID (GPT) ou a assinatura da MBR e NumeroParticao
 * diz qual partição é - é o que o kernel compara em root=PARTUUID=. */
typedef struct {
    EFI_DEVICE_PATH_PROTOCOL Cabecalho;
    UINT32 NumeroParticao;
    UINT64 InicioParticao;
    UINT64 TamanhoParticao;
    UINT8  Assinatura[16];
    UINT8  FormatoParticao; /* 1 = MBR, 2 = GPT */
    UINT8  AssinaturaMbr;   /* 0x01 = assinatura válida */
} EFI_HARDDRIVE_DEVICE_PATH;

#define TAMANHO_NO_DISCO_RIGIDO 42

/* -------------------------------------------------------------------------
 * Saída gráfica (GOP)
 * ------------------------------------------------------------------------- */
typedef enum {
    PixelRedGreenBlueReserved8BitPerColor = 0,
    PixelBlueGreenRedReserved8BitPerColor,
    PixelBitMask,
    PixelBltOnly
} EFI_GRAPHICS_PIXEL_FORMAT;

typedef struct {
    UINT32 Versao;
    UINT32 ResolucaoHorizontal;
    UINT32 ResolucaoVertical;
    EFI_GRAPHICS_PIXEL_FORMAT FormatoPixel;
    struct {
        UINT32 MascaraVermelho;
        UINT32 MascaraVerde;
        UINT32 MascaraAzul;
        UINT32 MascaraReservado;
    } InformacaoPixel;
    UINT32 PixelsPorLinha;
} EFI_GRAPHICS_OUTPUT_MODE_INFORMATION;

typedef struct {
    UINT32 MaxMode;
    UINT32 Mode;
    EFI_GRAPHICS_OUTPUT_MODE_INFORMATION *Informacao;
    UINTN TamanhoInformacao;
    EFI_PHYSICAL_ADDRESS BaseFrameBuffer;
    UINTN TamanhoFrameBuffer;
} EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE;

struct EFI_GRAPHICS_OUTPUT_PROTOCOL {
    EFI_STATUS (EFIAPI *QueryMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
                                  UINT32 Modo,
                                  UINTN *TamanhoInformacao,
                                  EFI_GRAPHICS_OUTPUT_MODE_INFORMATION **Info);
    EFI_STATUS (EFIAPI *SetMode)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
                                UINT32 Modo);
    EFI_STATUS (EFIAPI *Blt)(EFI_GRAPHICS_OUTPUT_PROTOCOL *This,
                            void *BufferBlt, UINT32 Operacao,
                            UINTN OrigemX, UINTN OrigemY,
                            UINTN DestinoX, UINTN DestinoY,
                            UINTN Largura, UINTN Altura, UINTN Delta);
    EFI_GRAPHICS_OUTPUT_PROTOCOL_MODE *Mode;
};

/* -------------------------------------------------------------------------
 * Sistemas de arquivos do firmware (usado para o log na ESP)
 * ------------------------------------------------------------------------- */
typedef struct EFI_FILE_PROTOCOL EFI_FILE_PROTOCOL;

struct EFI_FILE_PROTOCOL {
    UINT64 Revisao;
    EFI_STATUS (EFIAPI *Abrir)(EFI_FILE_PROTOCOL *This, EFI_FILE_PROTOCOL **Novo,
                              CHAR16 *Nome, UINT64 Modo, UINT64 Atributos);
    EFI_STATUS (EFIAPI *Fechar)(EFI_FILE_PROTOCOL *This);
    EFI_STATUS (EFIAPI *Apagar)(EFI_FILE_PROTOCOL *This);
    EFI_STATUS (EFIAPI *Ler)(EFI_FILE_PROTOCOL *This, UINTN *Tamanho, void *Buffer);
    EFI_STATUS (EFIAPI *Escrever)(EFI_FILE_PROTOCOL *This, UINTN *Tamanho, void *Buffer);
    EFI_STATUS (EFIAPI *ObterPosicao)(EFI_FILE_PROTOCOL *This, UINT64 *Posicao);
    EFI_STATUS (EFIAPI *DefinirPosicao)(EFI_FILE_PROTOCOL *This, UINT64 Posicao);
    EFI_STATUS (EFIAPI *ObterInfo)(EFI_FILE_PROTOCOL *This, EFI_GUID *Tipo,
                                  UINTN *Tamanho, void *Info);
    EFI_STATUS (EFIAPI *DefinirInfo)(EFI_FILE_PROTOCOL *This, EFI_GUID *Tipo,
                                    UINTN Tamanho, void *Info);
    EFI_STATUS (EFIAPI *Sincronizar)(EFI_FILE_PROTOCOL *This);
};

#define EFI_FILE_MODO_LER    0x0000000000000001ULL
#define EFI_FILE_MODO_GRAVAR 0x0000000000000002ULL
#define EFI_FILE_MODO_CRIAR  0x8000000000000000ULL

typedef struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL EFI_SIMPLE_FILE_SYSTEM_PROTOCOL;

struct EFI_SIMPLE_FILE_SYSTEM_PROTOCOL {
    UINT64 Revisao;
    EFI_STATUS (EFIAPI *AbrirVolume)(EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *This,
                                    EFI_FILE_PROTOCOL **Raiz);
};

/* -------------------------------------------------------------------------
 * GUIDs dos protocolos usados
 * ------------------------------------------------------------------------- */
extern const EFI_GUID efi_guid_loaded_image;
extern const EFI_GUID efi_guid_block_io;
extern const EFI_GUID efi_guid_gop;
extern const EFI_GUID efi_guid_device_path;
extern const EFI_GUID efi_guid_simple_file_system;

#endif /* BOINICIAR_EFI_H */
