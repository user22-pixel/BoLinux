#!/usr/bin/env bash
# BoLinux - verificação de atualização do sistema compilado.
#
# Carregado com "source" por gerar-pacotes.sh e rodar.sh. O compilar.sh grava
# build/.compilado ao terminar com sucesso; se qualquer fonte do sistema for
# mais nova que esse marcador, o conteúdo compilado (build/arvore e
# BoLinux.img) está desatualizado e não pode ser empacotado nem usado.
#
# Requer que o chamador defina RAIZ.

MARCADOR_ATUALIZADO="$RAIZ/build/.compilado"

# Fontes que influenciam o sistema compilado e a imagem.
FONTES_ATUALIZADO=(
    sistema raiz bootloader kernel/bolinux.fragmento
    BoIniciar/Makefile BoIniciar/efi.lds BoIniciar/include BoIniciar/src
    UltraFS/Makefile UltraFS/include UltraFS/kernel UltraFS/ferramentas
    linux-7.3.9
)

# Lista (até 5) fontes mais novas que a última compilação.
# Retorna 1 quando não há marcador de compilação concluída.
fontes_mais_novas() {
    [[ -f "$MARCADOR_ATUALIZADO" ]] || return 1
    find "${FONTES_ATUALIZADO[@]}" -type f \
        -newer "$MARCADOR_ATUALIZADO" 2>/dev/null | head -5 || true
    return 0
}

# Bloqueia a execução (usado antes de gerar pacotes).
verificar_sistema_atualizado() {
    local novas

    if ! novas="$(fontes_mais_novas)"; then
        erro "Nenhuma compilação concluída encontrada. Execute ./compilar.sh primeiro."
        exit 1
    fi

    if [[ -n "$novas" ]]; then
        erro "O sistema compilado está desatualizado. Conteúdo mais novo que a última compilação:"
        printf '%s\n' "$novas" | sed 's/^/     /' >&2
        erro "Execute ./compilar.sh antes de gerar os pacotes."
        exit 1
    fi
}

# Apenas avisa (usado ao iniciar a imagem no QEMU).
avisar_sistema_desatualizado() {
    local novas

    if ! novas="$(fontes_mais_novas)"; then
        return 0
    fi

    if [[ -n "$novas" ]]; then
        printf '\033[1;33m[AVISO]\033[0m Há conteúdo mais novo que a última compilação;\n' >&2
        printf '\033[1;33m[AVISO]\033[0m execute ./compilar.sh para atualizar o sistema e a imagem.\n' >&2
    fi
}
