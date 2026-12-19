#!/usr/bin/env bash
# BoLinux - script de compilação completo.
#
# Compila o kernel Linux já presente no projeto, compila as bibliotecas do
# sistema (lib*.bib), o init, o shell e os demais programas, monta o sistema
# raiz em forma natural de diretórios e arquivos, copia tudo para a imagem
# FAT e cria a imagem inicializável BoLinux.img pronta para o QEMU. Sem
# initramfs: o kernel monta a própria imagem como raiz.
#
# Uso: sudo ./compilar.sh
# Documentação: wiki/compilacao.md
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

DIR_KERNEL="$RAIZ/linux-7.3.9"
SAIDA="$RAIZ/build"
SAIDA_KERNEL="$SAIDA/kernel"
DIR_BIB="$SAIDA/bibliotecas"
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
# Bibliotecas do sistema e programas
# ---------------------------------------------------------------------------
compilar_programas() {
    info "Compilando as bibliotecas do sistema e os programas..."

    rm -rf "$DIR_BIB"
    mkdir -p "$ARVORE/programas" "$ARVORE/bib" "$DIR_BIB"

    local inc=(-I"$RAIZ/sistema/biblioteca")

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

    # Bibliotecas do sistema, todas com a extensão própria .bib e
    # carregadas em tempo de execução pelo carregador em /bib:
    #   libbo.bib        identidade da distribuição
    #   libterminal.bib  modo bruto e leitura de teclas
    #   libgrafica.bib   modo gráfico VGA/Bochs VBE
    #   libdisco.bib     discos, MBR e partições
    #   libbolsh.bib     tabela e comandos internos do shell
    local bib=(-shared -fPIC -O2 -Wall -Wextra -Wl,-rpath,/bib)

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libbo.bib \
        -o "$DIR_BIB/libbo.bib" "$RAIZ/sistema/biblioteca/versao.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libterminal.bib \
        -o "$DIR_BIB/libterminal.bib" "$RAIZ/sistema/biblioteca/terminal.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libgrafica.bib \
        -o "$DIR_BIB/libgrafica.bib" "$RAIZ/sistema/biblioteca/grafica.c"

    gcc "${bib[@]}" "${inc[@]}" -I"$gerado" -Wl,-soname,libdisco.bib \
        -o "$DIR_BIB/libdisco.bib" "$RAIZ/sistema/biblioteca/disco.c"

    # Rede e pacotes: suporte do sistema à internet e ao formato .bop.
    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,librede.bib \
        -o "$DIR_BIB/librede.bib" "$RAIZ/sistema/biblioteca/rede.c" -lssl -lcrypto

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libpacote.bib \
        -o "$DIR_BIB/libpacote.bib" "$RAIZ/sistema/biblioteca/pacote.c" -lcrypto

    # TLS (HTTPS) e assinaturas: bibliotecas do OpenSSL usadas pela librede
    # e pela libpacote, copiadas do sistema do compilador como a libc.
    local libssl libcrypto
    libssl="$(ldconfig -p | awk '/libssl\.so\.3 /{print $NF}' | tail -1)"
    libcrypto="$(ldconfig -p | awk '/libcrypto\.so\.3 /{print $NF}' | tail -1)"
    if [[ -z "$libssl" || -z "$libcrypto" ]]; then
        erro "OpenSSL não encontrado (instale libssl-dev)."
        exit 1
    fi
    cp -L "$libssl" "$ARVORE/bib/libssl.so.3"
    cp -L "$libcrypto" "$ARVORE/bib/libcrypto.so.3"

    # Dependências do OpenSSL (compressão) também vão para /bib.
    local dependencia
    for dependencia in libz.so.1 libzstd.so.1; do
        local origem
        origem="$(ldconfig -p | awk -v nome="$dependencia" '$1 == nome {print $NF}' | tail -1)"
        if [[ -z "$origem" ]]; then
            erro "Biblioteca $dependencia não encontrada (dependência do OpenSSL)."
            exit 1
        fi
        cp -L "$origem" "$ARVORE/bib/$dependencia"
    done

    # Certificados de segurança usados na verificação do HTTPS.
    local certificados="/etc/ssl/certs/ca-certificates.crt"
    if [[ ! -f "$certificados" ]]; then
        erro "Certificados de segurança não encontrados em $certificados"
        exit 1
    fi
    cp "$certificados" "$ARVORE/configuracoes/ca-certificados.pem"

    gcc "${bib[@]}" "${inc[@]}" -I"$RAIZ/sistema/bolsh" \
        -Wl,-soname,libbolsh.bib \
        -o "$DIR_BIB/libbolsh.bib" \
        "$RAIZ/sistema/bolsh/tabela.c" "$RAIZ/sistema/bolsh/comandos/"*.c \
        "$DIR_BIB/libdisco.bib" "$DIR_BIB/libpacote.bib"

    # Carregador dinâmico e biblioteca C do compilador: o carregador é o
    # primeiro programa do espaço de usuário e procura tudo em /bib.
    local carregador libc
    carregador="$(gcc -print-file-name=ld-linux-x86-64.so.2)"
    libc="$(gcc -print-file-name=libc.so.6)"
    cp "$carregador" "$ARVORE/bib/carregador.bib"
    cp "$libc" "$ARVORE/bib/libc.so.6"

    cp "$DIR_BIB/libbo.bib" "$DIR_BIB/libterminal.bib" \
       "$DIR_BIB/libgrafica.bib" "$DIR_BIB/libdisco.bib" \
       "$DIR_BIB/libbolsh.bib" "$DIR_BIB/librede.bib" \
       "$DIR_BIB/libpacote.bib" "$ARVORE/bib/"

    # Programas: o shell é um processo de espaço de usuário separado do
    # kernel; o init só o inicia com execve (chamada de sistema). Todos
    # usam o carregador e as bibliotecas de /bib em tempo de execução.
    local ligar=(-O2 -Wall -Wextra
                 -Wl,--dynamic-linker=/bib/carregador.bib
                 -Wl,-rpath,/bib)

    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/iniciar" \
        "$RAIZ/sistema/init/init.c" \
        "$DIR_BIB/libdisco.bib" \
        "$DIR_BIB/libbo.bib"

    gcc "${ligar[@]}" "${inc[@]}" -I"$RAIZ/sistema/bolsh" \
        -o "$ARVORE/programas/bolsh" \
        "$RAIZ/sistema/bolsh/bolsh.c" \
        "$DIR_BIB/libbolsh.bib" \
        "$DIR_BIB/libdisco.bib" \
        "$DIR_BIB/libpacote.bib" \
        "$DIR_BIB/librede.bib" \
        "$DIR_BIB/libbo.bib"

    # Servidor gráfico: programa separado do shell, com janela e terminal.
    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/programas/sergra" \
        "$RAIZ/sistema/sergra/"*.c \
        "$DIR_BIB/libgrafica.bib" \
        "$DIR_BIB/libterminal.bib"

    gcc "${ligar[@]}" "${inc[@]}" -I"$gerado" \
        -o "$ARVORE/programas/boinstall" \
        "$RAIZ/sistema/boinstall/"*.c \
        "$DIR_BIB/libdisco.bib" \
        "$DIR_BIB/libterminal.bib" \
        "$DIR_BIB/libbo.bib"

    # Auxiliar da roda do mouse no console de texto: lê a roda e injeta
    # Shift+Page Up/Page Down por um teclado virtual (uinput).
    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/programas/rodamouse" \
        "$RAIZ/sistema/rodamouse/rodamouse.c"

    strip "$ARVORE/iniciar" "$ARVORE/programas/bolsh" "$ARVORE/programas/sergra" \
        "$ARVORE/programas/boinstall" "$ARVORE/programas/rodamouse"
    ok "Bibliotecas e programas compilados."
}

# ---------------------------------------------------------------------------
# Árvore do sistema de arquivos raiz
# ---------------------------------------------------------------------------
montar_arvore() {
    info "Montando o sistema raiz do BoLinux..."

    rm -rf "$ARVORE"
    mkdir -p "$ARVORE"/{dev,dis,info,memoria,programas,configuracoes,cache}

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
    #    Mínimo de 32 MiB: o instalador clona esta imagem, então o sistema
    #    instalado herda o espaço (é nele que os pacotes baixados cabem).
    local bytes
    bytes="$(du -sb "$conteudo" | cut -f1)"
    local margem=$((2 * 1024 * 1024))
    local minimo=$((32 * 1024 * 1024))
    local total=$((bytes + margem))
    (( total < minimo )) && total=$minimo
    local megabytes=$(( (total + 1024 * 1024 - 1) / (1024 * 1024) ))

    dd if=/dev/zero of="$IMAGEM_TMP" bs=1M count="$megabytes" conv=sparse status=none

    # A imagem é um FAT puro, sem tabela de partições. Assim ela pode ser
    # montada diretamente por qualquer gerenciador de arquivos (o udevil do
    # Puppy, por exemplo, passa uid=/gid= - opções que o FAT aceita e que
    # sistemas de arquivos Linux como ext2/ext4/btrfs rejeitam), e também
    # inicializada como um disco comum pelo QEMU.
    LIMPAR_LOOP="$(losetup --find --show "$IMAGEM_TMP")"

    # FAT16 com a geometria escolhida pelo tamanho da imagem.
    mkfs.vfat -F 16 -n BOLINUX "$LIMPAR_LOOP" >/dev/null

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
    info "BoLinux v0.1 Build 0.8.2026 - compilação"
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
