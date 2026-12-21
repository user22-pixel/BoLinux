#!/usr/bin/env bash
# BoLinux - inicia a imagem BoLinux.img no QEMU.
#
# Uso:
#   ./rodar.sh            console serial no terminal
#   ./rodar.sh --janela   janela gráfica (requer ambiente gráfico)
#
# O BoLinux é iniciado por UEFI (firmware OVMF): o BoIniciar é entregue ao
# firmware pelo mecanismo de kernel do QEMU e lê o kernel do UltraFS em
# BoLinux.img - nenhuma partição FAT é usada.
#
# Para sair do QEMU: Ctrl+A e depois X.
# Documentação: wiki/execucao.md
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGEM="$RAIZ/BoLinux.img"
BOINICIAR="$RAIZ/BoIniciar/bin/BoIniciar.efi"

source "$RAIZ/verificar-atualizado.sh"
avisar_sistema_desatualizado

# Segundo disco do QEMU, destinado à instalação pelo boinstall.
# IMPORTANTE: se o arquivo já existe, ele NUNCA é apagado, recriado ou
# redimensionado - o sistema instalado nele sobrevive entre execuções.
DISCO_EXTRA="$RAIZ/disco-instalacao.img"
if [[ ! -f "$DISCO_EXTRA" ]]; then
    truncate -s 1G "$DISCO_EXTRA"
fi

# Firmware UEFI (OVMF) e cópia gravável da NVRAM.
OVMF_CODIGO="/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARIAVEIS_PADRAO="/usr/share/OVMF/OVMF_VARS_4M.fd"
OVMF_VARIAVEIS="$RAIZ/build/OVMF_VARS.fd"
mkdir -p "$RAIZ/build"
if [[ ! -f "$OVMF_VARIAVEIS" ]]; then
    cp "$OVMF_VARIAVEIS_PADRAO" "$OVMF_VARIAVEIS"
fi

MODO="terminal"

case "${1:-}" in
    --janela) MODO="janela" ;;
    "") ;;
    *)
        echo "Uso: $0 [--janela]" >&2
        exit 2
        ;;
esac

if [[ ! -f "$IMAGEM" ]]; then
    echo "A imagem BoLinux.img não existe. Execute primeiro: ./compilar.sh" >&2
    exit 1
fi

if [[ ! -f "$BOINICIAR" ]]; then
    echo "O BoIniciar.efi não existe. Execute primeiro: ./compilar.sh" >&2
    exit 1
fi

if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "QEMU não encontrado. Instale com: sudo apt-get install -y qemu-system-x86" >&2
    exit 1
fi

if [[ ! -f "$OVMF_CODIGO" || ! -f "$OVMF_VARIAVEIS_PADRAO" ]]; then
    echo "Firmware UEFI (OVMF) não encontrado em /usr/share/OVMF." >&2
    echo "Instale com: sudo apt-get install -y ovmf" >&2
    exit 1
fi

COMUM=(
    -m 256M
    -drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODIGO"
    -drive "if=pflash,format=raw,file=$OVMF_VARIAVEIS"
    -kernel "$BOINICIAR"
    -drive "file=$IMAGEM,format=raw,if=ide,index=0"
    -drive "file=$DISCO_EXTRA,format=raw,if=ide,index=1"
    -nic user,model=e1000
)

if [[ "$MODO" == "janela" ]]; then
    if [[ -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" ]]; then
        echo "Nenhum ambiente gráfico detectado (DISPLAY/WAYLAND_DISPLAY vazio)." >&2
        echo "Use o modo terminal: ./rodar.sh" >&2
        exit 1
    fi

    exec qemu-system-x86_64 "${COMUM[@]}" -display gtk
fi

exec qemu-system-x86_64 "${COMUM[@]}" -nographic
