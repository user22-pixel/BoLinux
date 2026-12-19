#!/usr/bin/env bash
# BoLinux - inicia a imagem BoLinux.img no QEMU.
#
# Uso:
#   ./rodar.sh            console serial no terminal
#   ./rodar.sh --janela   janela gráfica (requer ambiente gráfico)
#
# Para sair do modo terminal: Ctrl+A e depois X.
# Documentação: wiki/execucao.md
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGEM="$RAIZ/BoLinux.img"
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

if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "QEMU não encontrado. Instale com: sudo apt-get install -y qemu-system-x86" >&2
    exit 1
fi

if [[ "$MODO" == "janela" ]]; then
    if [[ -z "${DISPLAY:-}" && -z "${WAYLAND_DISPLAY:-}" ]]; then
        echo "Nenhum ambiente gráfico detectado (DISPLAY/WAYLAND_DISPLAY vazio)." >&2
        echo "Use o modo terminal: ./rodar.sh" >&2
        exit 1
    fi

    exec qemu-system-x86_64 \
        -name "BoLinux v0.1 Build 0.1.2026" \
        -m 256M \
        -drive file="$IMAGEM",format=raw,if=ide \
        -boot c \
        -display gtk
fi

exec qemu-system-x86_64 \
    -m 256M \
    -drive file="$IMAGEM",format=raw,if=ide \
    -boot c \
    -nographic
