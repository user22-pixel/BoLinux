#!/usr/bin/env bash
# BoIniciar - teste de integração: inicializa o BoLinux no QEMU com firmware
# UEFI (OVMF), sem nenhuma partição FAT, e verifica o bootloader, o menu e o
# kernel na saída serial.
#
# Requisitos: qemu-system-x86, ovmf e o BoLinux já compilado
# (BoLinux.img e BoIniciar/bin/BoIniciar.efi).
#
# Uso: BoIniciar/testes/integracao.sh
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BOINICIAR="$RAIZ/BoIniciar/bin/BoIniciar.efi"
IMAGEM="$RAIZ/BoLinux.img"
OVMF_CODIGO="/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARIAVEIS_PADRAO="/usr/share/OVMF/OVMF_VARS_4M.fd"
TRABALHO="$RAIZ/build/integracao"
LOG="$TRABALHO/serial.log"
VARIAVEIS="$TRABALHO/OVMF_VARS.fd"
IMAGEM_TESTE="$TRABALHO/BoLinux.img"
TEMPO="${TEMPO:-45}"

falhas=0

verificar() {
    if grep -q "$1" "$LOG"; then
        echo "  [ OK ] $2"
    else
        echo "  [FALHA] $2"
        falhas=$((falhas + 1))
    fi
}

for arquivo in "$BOINICIAR" "$IMAGEM"; do
    if [[ ! -f "$arquivo" ]]; then
        echo "Falta $arquivo - execute ./compilar.sh primeiro." >&2
        exit 1
    fi
done
for arquivo in "$OVMF_CODIGO" "$OVMF_VARIAVEIS_PADRAO"; do
    if [[ ! -f "$arquivo" ]]; then
        echo "Falta o firmware OVMF ($arquivo) - instale o pacote ovmf." >&2
        exit 1
    fi
done
if ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "QEMU não encontrado." >&2
    exit 1
fi

mkdir -p "$TRABALHO"
cp -f "$OVMF_VARIAVEIS_PADRAO" "$VARIAVEIS"

# Cópia da imagem com a tela em modo texto: o menu também sai pela serial,
# o que permite verificar o desenho do menu no teste.
cp -f "$IMAGEM" "$IMAGEM_TESTE"
printf 'titulo = BoLinux\ntempo = 3\npadrao = 1\nmenu = sim\ntela = texto\n\n[entrada]\nrotulo = BoLinux v0.2 Build 0.16.2026\ndesativada = sim\n\n[entrada]\nrotulo = BoLinux\noculta = sim\nkernel = /inicio/vmlinuz\nlinha = console=ttyS0,115200 quiet root=/dev/sda rootfstype=ultrafs ro rootwait=15 ip=dhcp init=/iniciar\n' > "$TRABALHO/boiniciar.conf"
# A BoLinux.img é um disco UEFI (GPT + ESP + UltraFS): o sistema está na
# segunda partição, que começa em 17 MiB.
DESLOCAMENTO=$((17 * 1024 * 1024))
"$RAIZ/UltraFS/bin/ultrafs" --deslocamento "$DESLOCAMENTO" rm "$IMAGEM_TESTE" /inicio/boiniciar.conf >/dev/null 2>&1 || true
"$RAIZ/UltraFS/bin/ultrafs" --deslocamento "$DESLOCAMENTO" gravar "$IMAGEM_TESTE" "$TRABALHO/boiniciar.conf" \
    /inicio/boiniciar.conf >/dev/null

echo "Iniciando o BoLinux no QEMU (UEFI/OVMF, sem FAT)..."
rm -f "$LOG"
timeout "$TEMPO" qemu-system-x86_64 \
    -m 256M \
    -drive "if=pflash,format=raw,readonly=on,file=$OVMF_CODIGO" \
    -drive "if=pflash,format=raw,file=$VARIAVEIS" \
    -kernel "$BOINICIAR" \
    -drive "file=$IMAGEM_TESTE,format=raw,if=ide,index=0" \
    -display none \
    -serial "file:$LOG" \
    -monitor none \
    -no-reboot || true

echo "Verificando a saída serial ($LOG):"
verificar 'BoIniciar 0.1'                 'bootloader BoIniciar executou'
verificar 'UltraFS encontrado'            'volume UltraFS localizado'
verificar 'BoLinux v0.2 Build 0.16.2026'  'entrada com a versão no menu'
verificar 'BoLinux:/#'                   'sistema iniciou até o shell (ttyS0)'

if [[ $falhas -eq 0 ]]; then
    echo "TESTE DE INTEGRAÇÃO PASSOU"
else
    echo "$falhas VERIFICAÇÃO(ÕES) FALHARAM"
    exit 1
fi
