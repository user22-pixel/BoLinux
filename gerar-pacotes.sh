#!/usr/bin/env bash
# BoLinux - gera os pacotes .bop do sistema e o índice assinado do repositório.
#
# O sistema compilado em build/arvore é empacotado como um único pacote
# geral (bolinux), com todos os componentes juntos (kernel, bootloader,
# base, shell, gráfico, instalador e rede).
# O pacote tem o seu manifesto, é publicado em build/repositorio/ e o
# índice é assinado com a chave privada do repositório. O índice lista TODOS
# os pacotes do repositório (os novos e os já publicados, sem limite), pois
# os pacotes são baixados exclusivamente pela internet - nada de pacote
# dentro da imagem do sistema. Os artefatos finais são copiados para
# BoLinux-Gerenciador-de-Pacotes/releases/.
#
# Requer: ./compilar.sh já executado e BoLinux-Gerenciador-de-Pacotes
# presente ao lado do projeto.
#
# Uso: ./gerar-pacotes.sh
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ARVORE="$RAIZ/build/arvore"
GERENCIADOR="$RAIZ/BoLinux-Gerenciador-de-Pacotes"
REPOSITORIO="$RAIZ/build/repositorio"
ESTAGIO="$RAIZ/build/pacotes"
RELEASES="$GERENCIADOR/releases"
CHAVE="$GERENCIADOR/chaves/principal.privada.pem"

info() { printf '\033[1;34m[BoLinux]\033[0m %s\n' "$*"; }
ok()   { printf '\033[1;32m[ OK ]\033[0m %s\n' "$*"; }
erro() { printf '\033[1;31m[ERRO]\033[0m %s\n' "$*" >&2; }

source "$RAIZ/verificar-atualizado.sh"

if [[ ! -d "$ARVORE" ]]; then
    erro "Sistema compilado não encontrado em $ARVORE. Execute ./compilar.sh primeiro."
    exit 1
fi

# Nunca empacotar conteúdo velho: o sistema compilado tem que ser o mais
# novo que as fontes (o marcador é gravado ao fim de cada compilação).
verificar_sistema_atualizado
if [[ ! -d "$GERENCIADOR" ]]; then
    erro "BoLinux-Gerenciador-de-Pacotes não encontrado em $GERENCIADOR."
    exit 1
fi
if [[ ! -f "$CHAVE" ]]; then
    erro "Chave privada do repositório não encontrada em $CHAVE."
    exit 1
fi

# Ferramentas do gerenciador (empacotar e gerar-indice).
if [[ ! -x "$GERENCIADOR/build/empacotar" || ! -x "$GERENCIADOR/build/gerar-indice" ]]; then
    info "Compilando as ferramentas do gerenciador de pacotes..."
    make -C "$GERENCIADOR" >/dev/null
fi

VERSAO_EXIBICAO="$(sed -n 's/^#define BOLINUX_VERSAO[[:space:]]*"\(.*\)"/\1/p' "$RAIZ/sistema/biblioteca/versao.h")"
# O identificador exibido é "v0.2"; nos pacotes a versão é só "0.2".
VERSAO="${VERSAO_EXIBICAO#v}"
BUILD="$(sed -n 's/^#define BOLINUX_BUILD[[:space:]]*"Build \(.*\)"/\1/p' "$RAIZ/sistema/biblioteca/versao.h")"
if [[ -z "$VERSAO" || -z "$BUILD" ]]; then
    erro "Não foi possível ler a versão/build em sistema/biblioteca/versao.h."
    exit 1
fi
DATA="$(date -u +%Y-%m-%dT%H:%M:%SZ)"

info "Pacotes do BoLinux $VERSAO_EXIBICAO build $BUILD"

# gerar <nome> <descrição> <dependências> <fornece> <<< lista de arquivos
# A lista tem um caminho por linha, relativo à raiz do sistema.
gerar() {
    local nome="$1" descricao="$2" dependencias="$3" fornece="$4"
    local destino="$ESTAGIO/$nome"
    local caminho modo

    rm -rf "$destino"
    mkdir -p "$destino/arquivos"

    {
        echo "formato = 1"
        echo
        echo "[pacote]"
        echo "nome = $nome"
        echo "versao = $VERSAO"
        echo "build = $BUILD"
        echo "arquitetura = x86_64"
        echo "descricao = $descricao"
        echo "data = $DATA"
        for modo in $fornece; do
            echo "fornece = $modo"
        done
        for modo in $dependencias; do
            echo "dependencia = $modo"
        done
        echo
    } > "$destino/PACOTE"

    while IFS= read -r caminho; do
        [[ -z "$caminho" ]] && continue
        if [[ ! -e "$ARVORE/$caminho" ]]; then
            erro "Arquivo ausente no sistema compilado: $caminho"
            exit 1
        fi
        mkdir -p "$destino/arquivos/$(dirname "$caminho")"
        cp -a "$ARVORE/$caminho" "$destino/arquivos/$caminho"
        modo="$(stat -c %a "$ARVORE/$caminho")"
        {
            echo "[arquivo]"
            echo "caminho = $caminho"
            echo "modo = 0$modo"
            echo
        } >> "$destino/PACOTE"
    done

    "$GERENCIADOR/build/empacotar" "$destino" \
        "$REPOSITORIO/$nome-$VERSAO-$BUILD.bop" >/dev/null
    ok "$nome-$VERSAO-$BUILD.bop"
}

rm -rf "$REPOSITORIO"
mkdir -p "$REPOSITORIO"

# Lista os arquivos do sistema compilado que entram no pacote (um por linha).
# O marcador do modo ao vivo é da imagem, não do sistema: nunca vai para o
# pacote - instalado num disco, ele faria o sistema subir em modo ao vivo.
listar_sistema() {
    (cd "$ARVORE" && find . -type f ! -path './inicio/ao-vivo' -printf '%P\n' | sort)
}

gerar bolinux \
    "Sistema BoLinux completo (build $BUILD)" "" \
    "kernel bootloader sistema-base shell grafico instalador rede pacotes" \
    < <(listar_sistema)

# Garantia: o pacote contém TODOS os arquivos do sistema compilado.
total_arvore="$(listar_sistema | wc -l)"
total_pacote="$(grep -c '^\[arquivo\]' "$ESTAGIO/bolinux/PACOTE")"
if [[ "$total_arvore" -ne "$total_pacote" ]]; then
    erro "Pacote incompleto: $total_pacote de $total_arvore arquivo(s)."
    exit 1
fi
ok "Pacote completo: $total_pacote arquivo(s) do sistema."

# O índice lista todos os pacotes do repositório: além dos recém-gerados,
# os que já estão publicados em releases/ (histórico de builds).
if compgen -G "$RELEASES/*.bop" > /dev/null; then
    for publicado in "$RELEASES"/*.bop; do
        cp -n "$publicado" "$REPOSITORIO/"
    done
fi

info "Gerando e assinando o índice do repositório..."
"$GERENCIADOR/build/gerar-indice" "$REPOSITORIO" principal "$CHAVE" >/dev/null

quantidade="$(grep -c '^\[pacote\]' "$REPOSITORIO/indice.bop")"
ok "Índice assinado com $quantidade pacote(s)."

info "Copiando os artefatos para $RELEASES..."
mkdir -p "$RELEASES"
cp "$REPOSITORIO"/*.bop "$RELEASES"/
cp "$REPOSITORIO/indice.bop" "$REPOSITORIO/indice.bop.assinatura" "$RELEASES/"
cp "$GERENCIADOR/chaves/principal.publica.pem" "$RELEASES/"

ok "Pacotes publicados em $RELEASES:"
grep -E '^nome =|^caminho =' "$REPOSITORIO/indice.bop" | paste - - | sed 's/^/   /'
