#!/usr/bin/env python3
"""Ajusta para a extensão fixa .bib os nomes das bibliotecas do sistema.

Regra do BoLinux: toda biblioteca instalada em /bib usa a extensão .bib -
nunca .so.N. As bibliotecas vindas do sistema do compilador (libc, OpenSSL,
zlib, zstd) trazem os nomes upstream no SONAME e nas entradas NEEDED deste
utilitário reescreve esses nomes no próprio arquivo ELF.

A substituição é feita na seção .dynstr: o nome novo é sempre menor que o
antigo, então os deslocamentos das demais strings continuam válidos (o
resto é preenchido com zeros). Arquivos que não têm o nome antigo ficam
intactos.

Uso: ajustar-bib.py arquivo...
"""
import struct
import sys

# Nome upstream -> nome fixo usado no BoLinux.
RENOMEAR = {
    "libc.so.6": "libc.bib",
    "libssl.so.3": "libssl.bib",
    "libcrypto.so.3": "libcrypto.bib",
    "libz.so.1": "libz.bib",
    "libzstd.so.1": "libzstd.bib",
}


def ler_cabecalhos(dados):
    if dados[:4] != b"\x7fELF" or dados[4] != 2 or dados[5] != 1:
        raise SystemExit("não é um ELF64 little-endian")
    desloc_secoes, = struct.unpack_from("<Q", dados, 0x28)
    tamanho, quantidade, indice_nomes = struct.unpack_from("<HHH", dados, 0x3A)
    cabecalhos = []
    for i in range(quantidade):
        base = desloc_secoes + i * tamanho
        nome, tipo = struct.unpack_from("<II", dados, base)
        deslocamento, = struct.unpack_from("<Q", dados, base + 0x18)
        tamanho_secao, = struct.unpack_from("<Q", dados, base + 0x20)
        cabecalhos.append((nome, tipo, deslocamento, tamanho_secao))
    return cabecalhos, indice_nomes


def inicios_de_strings(tabela):
    return {i for i, b in enumerate(tabela) if b != 0 and (i == 0 or tabela[i - 1] == 0)}


def ajustar(caminho):
    with open(caminho, "rb") as arquivo:
        dados = bytearray(arquivo.read())

    cabecalhos, indice_nomes = ler_cabecalhos(dados)
    _, _, desloc_nomes, tamanho_nomes = cabecalhos[indice_nomes]
    nomes = bytes(dados[desloc_nomes:desloc_nomes + tamanho_nomes])

    alvo = None
    for nome, tipo, deslocamento, tamanho in cabecalhos:
        fim = nomes.find(b"\0", nome)
        if nomes[nome:fim] == b".dynstr":
            alvo = (deslocamento, tamanho)
            break
    if alvo is None:
        raise SystemExit("%s: seção .dynstr não encontrada" % caminho)

    deslocamento, tamanho = alvo
    tabela = bytes(dados[deslocamento:deslocamento + tamanho])
    mudou = False

    for antigo, novo in RENOMEAR.items():
        referencia = antigo.encode() + b"\0"
        substituto = novo.encode()
        if len(substituto) >= len(referencia) - 1:
            raise SystemExit("%s: nome novo não é menor: %s" % (caminho, novo))

        posicao = 0
        while True:
            achado = tabela.find(referencia, posicao)
            if achado < 0:
                break
            posicao = achado + 1

            inicios = inicios_de_strings(tabela)
            if achado not in inicios:
                continue
            # Outra string não pode começar no meio do nome antigo (sufixo
            # compartilhado): a substituição a corromperia.
            if any(achado < i < achado + len(referencia) - 1 for i in inicios):
                print("%s: %s compartilha sufixo; mantido" % (caminho, antigo),
                      file=sys.stderr)
                continue

            tabela = (tabela[:achado] + substituto +
                      b"\0" * (len(referencia) - len(substituto)) +
                      tabela[achado + len(referencia):])
            mudou = True

    if mudou:
        dados[deslocamento:deslocamento + tamanho] = tabela
        with open(caminho, "wb") as arquivo:
            arquivo.write(dados)
    return mudou


def main():
    if len(sys.argv) < 2:
        print("Uso: %s arquivo..." % sys.argv[0], file=sys.stderr)
        return 2
    for caminho in sys.argv[1:]:
        if ajustar(caminho):
            print("ajustado: %s" % caminho)
    return 0


if __name__ == "__main__":
    sys.exit(main())
