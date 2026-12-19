#!/usr/bin/env bash
# BoLinux - script de compilação completo.
#
# Compila o kernel Linux já presente no projeto, compila o init e o shell,
# monta o sistema raiz em forma natural de diretórios e arquivos, copia tudo
# para a imagem FAT e cria a imagem inicializável BoLinux.img pronta para
# o QEMU. Sem initramfs: o kernel monta a própria imagem como raiz.
#
# Uso: sudo ./compilar.sh
# Documentação: wiki/compilacao.md
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DIR_KERNEL="$RAIZ/linux-7.3.9"
SAIDA="$RAIZ/build"
SAIDA_KERNEL="$SAIDA/kernel"
ARVORE="$SAIDA/arvore"
VMLINUZ="$SAIDA_KERNEL/arch/x86/boot/bzImage"
IMAGEM="$RAIZ/BoLinux.img"
IMAGEM_TMP="$SAIDA/BoLinux.img"
PONTO_MONTAGEM="$SAIDA/montagem"

# ---------------------------------------------------------------------------
# Mensagens
# ---------------------------------------------------------------------------
info()  { printf '\033[1;34m[BoLinux]\033[0m %s\n' "$*"; }
ok()    { printf '\033[1;32m[ OK ]\033[0m %s\n' "$*"; }
aviso() { printf '\033[1;33m[AVISO]\033[0m %s\n' "$*"; }
erro()  { printf '\033[1;31m[ERRO]\033[0m %s\n' "$*" >&2; }

# ---------------------------------------------------------------------------
# Verificações
# ---------------------------------------------------------------------------
verificar_dependencias() {
    local faltando=()
    local ferramenta

    for ferramenta in gcc make ld mkfs.vfat losetup mount umount syslinux dd find; do
        if ! command -v "$ferramenta" >/dev/null 2>&1; then
            faltando+=("$ferramenta")
        fi
    done

    if ((${#faltando[@]} > 0)); then
        erro "Ferramentas ausentes: ${faltando[*]}"
        echo "Instale com: sudo apt-get install -y build-essential dosfstools syslinux syslinux-common util-linux"
        echo "Veja também: wiki/dependencias.md"
        exit 1
    fi

    if [[ ! -f /usr/lib/syslinux/modules/bios/menu.c32 ]]; then
        erro "Módulo menu.c32 do SYSLINUX não encontrado (instale syslinux-common)."
        exit 1
    fi

    if [[ ! -f /usr/lib/syslinux/mbr/mbr.bin && ! -f /usr/lib/SYSLINUX/mbr.bin ]]; then
        erro "Código MBR do SYSLINUX não encontrado (instale syslinux-common)."
        exit 1
    fi

    if [[ ! -d "$DIR_KERNEL" ]]; then
        erro "Código-fonte do kernel não encontrado em: $DIR_KERNEL"
        exit 1
    fi

    if [[ $EUID -ne 0 ]]; then
        erro "Este script precisa ser executado como root para montar a imagem de disco."
        echo "Execute: sudo ./compilar.sh"
        exit 1
    fi
}

# ---------------------------------------------------------------------------
# Kernel
# ---------------------------------------------------------------------------
compilar_kernel() {
    info "Preparando a configuração do kernel..."

    mkdir -p "$SAIDA_KERNEL"

    if [[ ! -f "$SAIDA_KERNEL/.config" ]]; then
        make -C "$DIR_KERNEL" O="$SAIDA_KERNEL" tinyconfig
    fi

    # Mescla o fragmento do BoLinux sobre a configuração existente.
    "$DIR_KERNEL/scripts/kconfig/merge_config.sh" -m -O "$SAIDA_KERNEL" \
        "$SAIDA_KERNEL/.config" "$RAIZ/kernel/bolinux.fragmento" >/dev/null

    make -C "$DIR_KERNEL" O="$SAIDA_KERNEL" olddefconfig

    info "Compilando o kernel (isso pode levar alguns minutos)..."
    make -C "$DIR_KERNEL" O="$SAIDA_KERNEL" -j"$(nproc)" bzImage
    ok "Kernel compilado: $VMLINUZ"
}

# ---------------------------------------------------------------------------
# Programas do sistema (init e shell)
# ---------------------------------------------------------------------------
compilar_programas() {
    info "Compilando o init e o shell bolsh..."

    mkdir -p "$ARVORE/programas"

    gcc -static -O2 -Wall -Wextra \
        -I"$RAIZ/sistema/biblioteca" \
        -o "$ARVORE/iniciar" \
        "$RAIZ/sistema/init/init.c"

    gcc -static -O2 -Wall -Wextra \
        -I"$RAIZ/sistema/biblioteca" \
        -I"$RAIZ/sistema/bolsh" \
        -o "$ARVORE/programas/bolsh" \
        "$RAIZ/sistema/bolsh/bolsh.c" \
        "$RAIZ/sistema/bolsh/tabela.c" \
        "$RAIZ/sistema/bolsh/comandos/"*.c

    # Servidor gráfico: programa separado do shell.
    gcc -static -O2 -Wall -Wextra \
        -o "$ARVORE/programas/sergra" \
        "$RAIZ/sistema/sergra/sergra.c"

    # Instalador: embute o código MBR do SYSLINUX como vetor C.
    local mbr="/usr/lib/syslinux/mbr/mbr.bin"
    [[ -f "$mbr" ]] || mbr="/usr/lib/SYSLINUX/mbr.bin"
    local gerado="$SAIDA/gerado"
    mkdir -p "$gerado"
    {
        echo "/* Gerado por compilar.sh a partir de $mbr. Não edite. */"
        echo "static const unsigned char mbr_bin[] = {"
        od -An -v -tu1 "$mbr" | tr -s ' ' | sed -e 's/^ //' -e 's/ /,/g' -e 's/$/,/'
        echo "};"
        echo "static const unsigned int mbr_bin_len = sizeof(mbr_bin);"
    } > "$gerado/mbr_bin.h"

    gcc -static -O2 -Wall -Wextra \
        -I"$RAIZ/sistema/biblioteca" \
        -I"$gerado" \
        -o "$ARVORE/programas/boinstall" \
        "$RAIZ/sistema/boinstall/"*.c

    strip "$ARVORE/iniciar" "$ARVORE/programas/bolsh" "$ARVORE/programas/sergra" \
        "$ARVORE/programas/boinstall"
    ok "Programas compilados."
}

# ---------------------------------------------------------------------------
# Árvore do sistema de arquivos raiz
# ---------------------------------------------------------------------------
montar_arvore() {
    info "Montando o sistema raiz do BoLinux..."

    rm -rf "$ARVORE"
    mkdir -p "$ARVORE"/{dev,programas,configuracoes}

    cp -a "$RAIZ/raiz/." "$ARVORE/"

    compilar_programas

    ok "Sistema raiz pronto em: $ARVORE"
}

# ---------------------------------------------------------------------------
# Imagem de disco
# ---------------------------------------------------------------------------
LIMPAR_LOOP=""
LIMPAR_MONTAGEM=0

# No Puppy Linux o "umount" é um wrapper que desanexa o dispositivo de loop
# com "-d" antes da escrita terminar, corrompendo o sistema de arquivos.
# Usamos a versão completa quando ela existir.
UMOUNT="umount"
if command -v umount-FULL >/dev/null 2>&1; then
    UMOUNT="umount-FULL"
fi

limpar() {
    set +e
    if [[ $LIMPAR_MONTAGEM -eq 1 ]]; then
        "$UMOUNT" "$PONTO_MONTAGEM" 2>/dev/null
    fi
    if [[ -n "$LIMPAR_LOOP" ]]; then
        losetup -d "$LIMPAR_LOOP" 2>/dev/null
    fi
}
trap limpar EXIT

gerar_imagem() {
    info "Criando a imagem de disco BoLinux.img..."

    local modulos_syslinux="/usr/lib/syslinux/modules/bios"
    local conteudo="$SAIDA/conteudo"

    mkdir -p "$SAIDA" "$PONTO_MONTAGEM"

    # 1. Junta todo o conteúdo da imagem em um diretório.
    rm -rf "$conteudo"
    mkdir -p "$conteudo/inicio" "$conteudo/syslinux"
    cp -a "$ARVORE/." "$conteudo/"
    cp "$VMLINUZ" "$conteudo/inicio/vmlinuz"
    cp "$RAIZ/bootloader/syslinux/syslinux.cfg" "$conteudo/syslinux/syslinux.cfg"
    cp "$modulos_syslinux/menu.c32" "$modulos_syslinux/libutil.c32" "$conteudo/syslinux/"

    # 2. O tamanho da imagem é o tamanho real do conteúdo mais uma margem para
    #    os arquivos do SYSLINUX (ldlinux.sys/ldlinux.c32) e a estrutura FAT.
    local bytes
    bytes="$(du -sb "$conteudo" | cut -f1)"
    local margem=$((2 * 1024 * 1024))
    local megabytes=$(( (bytes + margem + 1024 * 1024 - 1) / (1024 * 1024) ))

    dd if=/dev/zero of="$IMAGEM_TMP" bs=1M count="$megabytes" status=none

    # A imagem é um FAT puro, sem tabela de partições. Assim ela pode ser
    # montada diretamente por qualquer gerenciador de arquivos (o udevil do
    # Puppy, por exemplo, passa uid=/gid= - opções que o FAT aceita e que
    # sistemas de arquivos Linux como ext2/ext4/btrfs rejeitam), e também
    # inicializada como um disco comum pelo QEMU.
    LIMPAR_LOOP="$(losetup --find --show "$IMAGEM_TMP")"

    # FAT16 com clusters de 1 setor: válido para o tamanho atual (~alguns MiB).
    mkfs.vfat -F 16 -s 1 -n BOLINUX "$LIMPAR_LOOP" >/dev/null

    mount "$LIMPAR_LOOP" "$PONTO_MONTAGEM"
    LIMPAR_MONTAGEM=1

    # O sistema raiz inteiro fica na imagem, em diretórios e arquivos comuns.
    cp -a "$conteudo/." "$PONTO_MONTAGEM/"

    sync
    "$UMOUNT" "$PONTO_MONTAGEM"
    LIMPAR_MONTAGEM=0

    info "Instalando o SYSLINUX na imagem..."
    syslinux --install "$LIMPAR_LOOP"

    losetup -d "$LIMPAR_LOOP" 2>/dev/null || true
    LIMPAR_LOOP=""

    mv -f "$IMAGEM_TMP" "$IMAGEM"

    ok "Imagem criada: $IMAGEM"
}

# ---------------------------------------------------------------------------
# Principal
# ---------------------------------------------------------------------------
main() {
    info "BoLinux v0.1 Build 0.3.2026 - compilação"
    verificar_dependencias
    montar_arvore
    compilar_kernel
    gerar_imagem

    echo
    ok "Compilação concluída com sucesso!"
    echo "   Imagem pronta para execução: $IMAGEM"
    echo "   Execute no QEMU com: ./rodar.sh"
}

main "$@"
