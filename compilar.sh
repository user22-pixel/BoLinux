#!/usr/bin/env bash
# BoLinux - script de compilação completo.
#
# Compila o kernel Linux já presente no projeto (com o UltraFS embutido),
# compila as bibliotecas do sistema (lib*.bib), o init, o shell e os demais
# programas, monta o sistema raiz em forma natural de diretórios e arquivos e
# cria a imagem inicializável BoLinux.img pronta para o QEMU. Sem initramfs:
# o kernel monta a própria imagem como raiz.
#
# A imagem é um único volume UltraFS com todo o sistema, sem área de boot
# FAT: o bootloader próprio BoIniciar lê o kernel diretamente do UltraFS.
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
MARCADOR="$SAIDA/.compilado"
DIR_ULTRAFS="$RAIZ/UltraFS"
DIR_BOINICIAR="$RAIZ/BoIniciar"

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

    for ferramenta in gcc make ld ar objcopy truncate du find \
                      mkfs.vfat mmd mcopy sfdisk; do
        if ! command -v "$ferramenta" >/dev/null 2>&1; then
            faltando+=("$ferramenta")
        fi
    done

    if ((${#faltando[@]} > 0)); then
        erro "Ferramentas ausentes: ${faltando[*]}"
        echo "Instale com: sudo apt-get install -y build-essential binutils coreutils dosfstools mtools"
        echo "Veja também: wiki/dependencias.md"
        exit 1
    fi

    if [[ ! -d "$DIR_KERNEL" ]]; then
        erro "Código-fonte do kernel não encontrado em: $DIR_KERNEL"
        exit 1
    fi
}

# ---------------------------------------------------------------------------
# UltraFS (sistema de arquivos próprio)
# ---------------------------------------------------------------------------
compilar_ultrafs() {
    info "Compilando o UltraFS (núcleo e ferramentas)..."

    make -C "$DIR_ULTRAFS" -j"$(nproc)" >/dev/null

    # Reintegra o driver na árvore do kernel: garante que o kernel seja
    # compilado sempre com a versão atual do UltraFS.
    make -C "$DIR_ULTRAFS" kernel >/dev/null

    ok "UltraFS compilado: $DIR_ULTRAFS/bin"
}

# ---------------------------------------------------------------------------
# Bootloader próprio (BoIniciar)
# ---------------------------------------------------------------------------
compilar_boiniciar() {
    info "Compilando o bootloader BoIniciar (UEFI)..."

    make -C "$DIR_BOINICIAR" -j"$(nproc)" >/dev/null

    if [[ ! -s "$DIR_BOINICIAR/bin/BoIniciar.efi" ]]; then
        erro "BoIniciar.efi não foi gerado."
        exit 1
    fi

    ok "Bootloader compilado: $DIR_BOINICIAR/bin/BoIniciar.efi"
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

    # Bibliotecas do sistema, todas com a extensão própria .bib e
    # carregadas em tempo de execução pelo carregador em /bib:
    #   libbo.bib        identidade da distribuição
    #   libterminal.bib  modo bruto e leitura de teclas
    #   libgrafica.bib   tela gráfica pelo framebuffer da UEFI
    #   libdisco.bib     discos, GPT e partições
    #   libbolsh.bib     tabela e comandos internos do shell
    local bib=(-shared -fPIC -O2 -Wall -Wextra -Wl,-rpath,/bib)

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libbo.bib \
        -o "$DIR_BIB/libbo.bib" "$RAIZ/sistema/biblioteca/versao.c"

    # Bibliotecas gráficas próprias do BoLinux (sistema/grafica/<módulo>):
    #   libbuffer.bib      superfícies de imagem ARGB8888
    #   librender.bib      rasterização 2D (linhas, formas, gradientes, imagens)
    #   libfonte.bib       carregamento de fontes (PSF1/PSF2 e fonte do console)
    #   libtexto.bib       medida e desenho de texto UTF-8
    #   libentrada.bib     teclado, mouse e touchpad (evdev)
    #   libaceleracao.bib  recursos gráficos do sistema (DRM/GPU/software)
    #   libcompositor.bib  composição de superfícies por região danificada
    #   libgrafica.bib     DRM/KMS: tela, modos, buffers e troca de página
    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libbuffer.bib \
        -o "$DIR_BIB/libbuffer.bib" "$RAIZ/sistema/grafica/buffer/buffer.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,librender.bib \
        -o "$DIR_BIB/librender.bib" "$RAIZ/sistema/grafica/render/render.c" \
        "$DIR_BIB/libbuffer.bib"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libfonte.bib \
        -o "$DIR_BIB/libfonte.bib" "$RAIZ/sistema/grafica/fonte/fonte.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libtexto.bib \
        -o "$DIR_BIB/libtexto.bib" "$RAIZ/sistema/grafica/texto/texto.c" \
        "$DIR_BIB/libfonte.bib" "$DIR_BIB/librender.bib" "$DIR_BIB/libbuffer.bib"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libentrada.bib \
        -o "$DIR_BIB/libentrada.bib" "$RAIZ/sistema/grafica/entrada/entrada.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libaceleracao.bib \
        -o "$DIR_BIB/libaceleracao.bib" "$RAIZ/sistema/grafica/aceleracao/aceleracao.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libcompositor.bib \
        -o "$DIR_BIB/libcompositor.bib" "$RAIZ/sistema/grafica/compositor/compositor.c" \
        "$DIR_BIB/libbuffer.bib"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libterminal.bib \
        -o "$DIR_BIB/libterminal.bib" "$RAIZ/sistema/biblioteca/terminal.c"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libgrafica.bib \
        -o "$DIR_BIB/libgrafica.bib" "$RAIZ/sistema/grafica/drm/grafica.c" \
        "$DIR_BIB/libbuffer.bib" "$DIR_BIB/librender.bib" \
        "$DIR_BIB/libaceleracao.bib"

    gcc "${bib[@]}" "${inc[@]}" -Wl,-soname,libdisco.bib \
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
    cp -L "$libssl" "$ARVORE/bib/libssl.bib"
    cp -L "$libcrypto" "$ARVORE/bib/libcrypto.bib"

    # Dependências do OpenSSL (compressão) também vão para /bib, sempre com
    # a extensão fixa .bib.
    local dependencia destino
    for par in "libz.so.1 libz.bib" "libzstd.so.1 libzstd.bib"; do
        dependencia="${par%% *}"
        destino="${par##* }"
        local origem
        origem="$(ldconfig -p | awk -v nome="$dependencia" '$1 == nome {print $NF}' | tail -1)"
        if [[ -z "$origem" ]]; then
            erro "Biblioteca $dependencia não encontrada (dependência do OpenSSL)."
            exit 1
        fi
        cp -L "$origem" "$ARVORE/bib/$destino"
    done

    # Certificados de segurança usados na verificação do HTTPS.
    local certificados="/etc/ssl/certs/ca-certificates.crt"
    if [[ ! -f "$certificados" ]]; then
        erro "Certificados de segurança não encontrados em $certificados"
        exit 1
    fi
    cp "$certificados" "$ARVORE/configuracoes/ca-certificados.cert"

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
    cp "$libc" "$ARVORE/bib/libc.bib"

    cp "$DIR_BIB/libbo.bib" "$DIR_BIB/libterminal.bib" \
       "$DIR_BIB/libgrafica.bib" "$DIR_BIB/libdisco.bib" \
       "$DIR_BIB/libbolsh.bib" "$DIR_BIB/librede.bib" \
       "$DIR_BIB/libpacote.bib" \
       "$DIR_BIB/libbuffer.bib" "$DIR_BIB/librender.bib" \
       "$DIR_BIB/libfonte.bib" "$DIR_BIB/libtexto.bib" \
       "$DIR_BIB/libentrada.bib" "$DIR_BIB/libaceleracao.bib" \
       "$DIR_BIB/libcompositor.bib" "$ARVORE/bib/"

    # Programas: o shell é um processo de espaço de usuário separado do
    # kernel; o init só o inicia com execve (chamada de sistema). Todos
    # usam o carregador e as bibliotecas de /bib em tempo de execução.
    local ligar=(-O2 -Wall -Wextra
                 -Wl,--dynamic-linker=/bib/carregador.bib
                 -Wl,-rpath,/bib)

    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/iniciar" \
        "$RAIZ/sistema/init/init.c" \
        "$RAIZ/sistema/init/rodamouse.c" \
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
        "$DIR_BIB/libcompositor.bib" \
        "$DIR_BIB/libtexto.bib" \
        "$DIR_BIB/libfonte.bib" \
        "$DIR_BIB/libentrada.bib" \
        "$DIR_BIB/libaceleracao.bib" \
        "$DIR_BIB/librender.bib" \
        "$DIR_BIB/libbuffer.bib" \
        "$DIR_BIB/libterminal.bib"

    # Gerenciador de arquivos: programa nativo que pede a janela ao sergra.
    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/programas/arquivos" \
        "$RAIZ/sistema/arquivos/main.c"

    gcc "${ligar[@]}" "${inc[@]}" \
        -o "$ARVORE/programas/boinstall" \
        "$RAIZ/sistema/boinstall/"*.c \
        "$DIR_BIB/libdisco.bib" \
        "$DIR_BIB/libterminal.bib" \
        "$DIR_BIB/libbo.bib"

    # Ferramenta do UltraFS usada pelo instalador para crescer o sistema de
    # arquivos até o tamanho real do disco de destino.
    gcc "${ligar[@]}" "${inc[@]}" -I"$DIR_ULTRAFS/include" \
        -o "$ARVORE/programas/ultra" \
        "$DIR_ULTRAFS/ferramentas/ultrafs-expandir.c" \
        "$DIR_ULTRAFS/build/libultrafs.a"

    strip "$ARVORE/iniciar" "$ARVORE/programas/bolsh" "$ARVORE/programas/sergra" \
        "$ARVORE/programas/arquivos" \
        "$ARVORE/programas/boinstall" \
        "$ARVORE/programas/ultra"

    # Extensão fixa .bib também para as bibliotecas do compilador: reescreve
    # SONAME/NEEDED (libc.so.6 -> libc.bib etc.) dentro dos ELFs de /bib e
    # dos programas.
    python3 "$RAIZ/ferramentas/ajustar-bib.py" \
        "$ARVORE/iniciar" "$ARVORE"/programas/* "$ARVORE"/bib/*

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
gerar_imagem() {
    info "Criando a imagem de disco BoLinux.img (UEFI)..."

    local raiz="$SAIDA/raiz.ufs"
    local esp="$SAIDA/esp.img"

    mkdir -p "$SAIDA"

    # 1. Kernel, bootloader, menu e marcador do modo ao vivo em /inicio.
    #    O marcador /inicio/ao-vivo diz ao init que o sistema roda da imagem
    #    (copia para a RAM); o instalador o remove do sistema copiado para o
    #    disco.
    mkdir -p "$ARVORE/inicio"
    cp "$VMLINUZ" "$ARVORE/inicio/vmlinuz"
    cp "$DIR_BOINICIAR/bin/BoIniciar.efi" "$ARVORE/inicio/BoIniciar.efi"
    cp "$RAIZ/bootloader/boiniciar/boiniciar.conf" \
        "$ARVORE/inicio/boiniciar.conf"
    : > "$ARVORE/inicio/ao-vivo"

    # 2. ESP (FAT) com o bootloader no caminho padrão do firmware UEFI:
    #    o firmware carrega /EFI/BOOT/BOOTX64.EFI sem entrada NVRAM.
    rm -f "$esp"
    truncate -s 16M "$esp"
    mkfs.vfat -F 16 -n BOLINUXESP "$esp" >/dev/null
    mmd -i "$esp" ::/EFI ::/EFI/BOOT
    mcopy -i "$esp" -o "$DIR_BOINICIAR/bin/BoIniciar.efi" ::/EFI/BOOT/BOOTX64.EFI

    # 3. O volume UltraFS é criado com folga para a cópia e depois recortado
    #    para o tamanho exato usado.
    rm -f "$raiz"
    local bytes
    bytes="$(du -sb "$ARVORE" | cut -f1)"
    local blocos=$(( (bytes + bytes / 2 + 8 * 1024 * 1024 + 4095) / 4096 ))
    truncate -s $((blocos * 4096)) "$raiz"

    "$DIR_ULTRAFS/bin/mkfs.ultrafs" -q -L BOLINUX "$raiz"
    "$DIR_ULTRAFS/bin/ultrafs" popular "$raiz" "$ARVORE" /
    "$DIR_ULTRAFS/bin/ultrafs-expandir" --exato "$raiz" >/dev/null

    # 4. A imagem é um disco UEFI completo: GPT com a ESP (carregada pelo
    #    firmware) e o UltraFS ao lado. Serve tanto para o QEMU quanto para
    #    dd em pendrive/hardware real - o BoIniciar acha o UltraFS na
    #    segunda partição e o kernel usa root=PARTUUID.
    local inicio_esp=2048 setores_esp=32768 setores_gpt=34
    local inicio_sistema=$((inicio_esp + setores_esp))
    local setores_sistema=$(( ($(stat -c %s "$raiz") + 511) / 512 ))
    rm -f "$IMAGEM"
    truncate -s $(( (inicio_sistema + setores_sistema + setores_gpt) * 512 )) "$IMAGEM"
    sfdisk "$IMAGEM" >/dev/null <<EOF
label: gpt
start=$inicio_esp, size=$setores_esp, type=U
start=$inicio_sistema, size=$setores_sistema, type=L
EOF
    dd if="$esp" of="$IMAGEM" bs=512 seek=$inicio_esp conv=notrunc status=none
    dd if="$raiz" of="$IMAGEM" bs=512 seek=$inicio_sistema conv=notrunc status=none

    ok "Imagem criada: $IMAGEM ($(( $(stat -c %s "$IMAGEM") / 1024 )) KiB)"
}

# ---------------------------------------------------------------------------
# Principal
# ---------------------------------------------------------------------------
main() {
    info "BoLinux v0.2 Build 0.19.2026 - compilação"

    # O marcador só existe após uma compilação concluída: gerar-pacotes.sh e
    # rodar.sh o usam para garantir que nada antigo seja empacotado ou usado.
    rm -f "$MARCADOR"

    verificar_dependencias
    compilar_ultrafs
    montar_arvore
    compilar_kernel
    compilar_boiniciar
    gerar_imagem

    date -u +%Y-%m-%dT%H:%M:%SZ > "$MARCADOR"

    # Pacotes sempre atualizados: com a árvore recém-compilada, gera o .bop
    # e o índice assinado do repositório. Sem o gerenciador (diretório
    # opcional) o build do sistema continua normalmente.
    if [[ -d "$RAIZ/BoLinux-Gerenciador-de-Pacotes" ]]; then
        info "Gerando os pacotes .bop do repositório..."
        "$RAIZ/gerar-pacotes.sh"
    else
        aviso "BoLinux-Gerenciador-de-Pacotes ausente: .bop não gerado."
    fi

    echo
    ok "Compilação concluída com sucesso!"
    echo "   Imagem pronta para execução: $IMAGEM"
    echo "   Execute no QEMU com: ./rodar.sh"
    echo "   Pendrive/hardware real: grave $IMAGEM com dd (UEFI)"
}

main "$@"
