#!/usr/bin/env bash
# UltraFS - teste de ponta a ponta com as ferramentas de linha de comando.
set -euo pipefail

AQUI="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BIN="$AQUI/bin"
TMP="${TMPDIR:-/initrd/mnt/tmpfs/tmp}/ultrafs-cli-$$"
IMAGEM="$TMP/imagem.ufs"
falhas=0

falhou() { echo "FALHOU: $*" >&2; falhas=$((falhas + 1)); }

mkdir -p "$TMP"
trap 'rm -rf "$TMP"' EXIT

truncate -s 8M "$IMAGEM"

"$BIN/mkfs.ultrafs" -q -L CLI "$IMAGEM" || falhou "mkfs"

printf 'linha um\nlinha dois\n' > "$TMP/texto.txt"
mkdir -p "$TMP/arvore/sub"
printf 'grande\n' > "$TMP/arvore/sub/grande.txt"
chmod 0640 "$TMP/arvore/sub/grande.txt"

"$BIN/ultrafs" popular "$IMAGEM" "$TMP/arvore" /raiz || falhou "popular"
"$BIN/ultrafs" gravar "$IMAGEM" "$TMP/texto.txt" /raiz/texto.txt || falhou "gravar"

saida="$("$BIN/ultrafs" cat "$IMAGEM" /raiz/sub/grande.txt)"
[[ "$saida" == "grande" ]] || falhou "cat do arquivo popularizado"

saida="$("$BIN/ultrafs" cat "$IMAGEM" /raiz/texto.txt)"
[[ "$saida" == "$(printf 'linha um\nlinha dois')" ]] || falhou "cat do arquivo gravado"

"$BIN/ultrafs" ls -l "$IMAGEM" /raiz/sub | grep -q 'grande.txt' || falhou "ls"

"$BIN/ultrafs" extrair "$IMAGEM" /raiz/sub/grande.txt "$TMP/extraido.txt" || falhou "extrair"
cmp -s "$TMP/arvore/sub/grande.txt" "$TMP/extraido.txt" || falhou "conteúdo extraído difere"

# fsck limpo
"$BIN/fsck.ultrafs" "$IMAGEM" >/dev/null || falhou "fsck limpo"

# Corrupção proposital (em uma cópia): estraga um bloco de diretório.
cp "$IMAGEM" "$TMP/corrompida.ufs"
printf 'LIXO' | dd of="$TMP/corrompida.ufs" bs=1 seek=$((147 * 4096 + 64)) conv=notrunc status=none
"$BIN/fsck.ultrafs" -n "$TMP/corrompida.ufs" >/dev/null 2>&1 && falhou "fsck não detectou corrupção"

# Ajuste exato: a imagem deve encolher para o tamanho usado.
tamanho_antes=$(stat -c %s "$IMAGEM")
"$BIN/ultrafs-expandir" --exato "$IMAGEM" >/dev/null || falhou "ajuste exato"
tamanho_depois=$(stat -c %s "$IMAGEM")
(( tamanho_depois < tamanho_antes )) || falhou "imagem não encolheu"
"$BIN/fsck.ultrafs" "$IMAGEM" >/dev/null || falhou "fsck depois do ajuste exato"

# Expansão para usar todo o espaço disponível.
truncate -s 32M "$IMAGEM"
"$BIN/ultrafs-expandir" "$IMAGEM" >/dev/null || falhou "expandir"
"$BIN/fsck.ultrafs" "$IMAGEM" >/dev/null || falhou "fsck depois de expandir"
[[ "$("$BIN/ultrafs" info "$IMAGEM" | awk '/blocos:/{print $2; exit}')" == "8192" ]] \
    || falhou "volume não chegou aos 8192 blocos"

if ((falhas > 0)); then
    echo "testar.sh: $falhas falha(s)" >&2
    exit 1
fi
echo "testar.sh: OK"
