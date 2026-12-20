/* BoIniciar - utilitários sobre os serviços UEFI.
 *
 * Alocação de memória, acesso a protocolos, conversão de texto e descrição
 * de códigos de erro do firmware.
 */
#include "boiniciar.h"

/* GUID dos protocolos usados pelo bootloader. */
const EFI_GUID efi_guid_loaded_image =
    EFI_GUID_INICIALIZAR(0x5B1B31A1, 0x9562, 0x11D2,
                         0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B);
const EFI_GUID efi_guid_block_io =
    EFI_GUID_INICIALIZAR(0x964E5B21, 0x6459, 0x11D2,
                         0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B);
const EFI_GUID efi_guid_gop =
    EFI_GUID_INICIALIZAR(0x9042A9DE, 0x23DC, 0x4A38,
                         0x96, 0xFB, 0x7A, 0xDE, 0xD0, 0x80, 0x51, 0x6A);
const EFI_GUID efi_guid_device_path =
    EFI_GUID_INICIALIZAR(0x09576E91, 0x6D3F, 0x11D2,
                         0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B);
const EFI_GUID efi_guid_simple_file_system =
    EFI_GUID_INICIALIZAR(0x964E5B22, 0x6459, 0x11D2,
                         0x8E, 0x39, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B);

void efi_copiar_memoria(void *destino, const void *origem, UINTN tamanho)
{
    efi_st->BootServices->CopyMem(destino, origem, tamanho);
}

void efi_preencher_memoria(void *destino, UINTN tamanho, UINT8 valor)
{
    efi_st->BootServices->SetMem(destino, tamanho, valor);
}

EFI_STATUS efi_alocar(UINTN tamanho, void **saida)
{
    *saida = NULL;
    if (tamanho == 0)
        return EFI_INVALID_PARAMETER;

    return efi_st->BootServices->AllocatePool(EfiLoaderData, tamanho, saida);
}

void efi_liberar(void *ponteiro)
{
    if (ponteiro != NULL)
        efi_st->BootServices->FreePool(ponteiro);
}

EFI_STATUS efi_obter_protocolo(EFI_HANDLE handle, const EFI_GUID *guid,
                              void **interface)
{
    return efi_st->BootServices->HandleProtocol(handle, (EFI_GUID *)guid,
                                                interface);
}

const char *efi_descricao_status(EFI_STATUS status)
{
    switch (status) {
    case EFI_SUCCESS:            return "sucesso";
    case EFI_LOAD_ERROR:         return "erro de carga";
    case EFI_INVALID_PARAMETER:  return "parâmetro inválido";
    case EFI_UNSUPPORTED:        return "não suportado";
    case EFI_BAD_BUFFER_SIZE:    return "tamanho de buffer inválido";
    case EFI_BUFFER_TOO_SMALL:   return "buffer pequeno demais";
    case EFI_NOT_READY:          return "não pronto";
    case EFI_DEVICE_ERROR:       return "erro de dispositivo";
    case EFI_WRITE_PROTECTED:    return "protegido contra escrita";
    case EFI_OUT_OF_RESOURCES:   return "memória insuficiente";
    case EFI_NOT_FOUND:         return "não encontrado";
    case EFI_TIMEOUT:           return "tempo esgotado";
    case EFI_ABORTED:           return "abortado";
    default:                    return "erro desconhecido";
    }
}

void efi_imprimir(const char *texto)
{
    CHAR16 buffer[260];
    size_t i = 0;

    while (*texto != '\0') {
        i = 0;
        while (*texto != '\0' && *texto != '\n' && i < 254)
            buffer[i++] = (CHAR16)(unsigned char)*texto++;
        buffer[i++] = '\r';
        buffer[i++] = '\n';
        buffer[i] = 0;
        efi_st->ConOut->OutputString(efi_st->ConOut, buffer);
        if (*texto == '\n')
            texto++;
    }
}

void efi_imprimir_linha(const char *texto)
{
    efi_imprimir(texto);
    efi_imprimir("\n");
}
