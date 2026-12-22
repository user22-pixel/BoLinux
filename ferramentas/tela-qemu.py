#!/usr/bin/env python3
"""BoLinux - captura e analisa a tela do BoLinux no QEMU.

Sobe a imagem no QEMU com o console serial e o monitor em sockets Unix,
digita comandos no shell (bolsh), tira uma captura do framebuffer da VGA
(comando "screendump" do monitor) e analisa os pixels: dimensões,
histograma de cores, área não preta e amostras - além de gravar um PNG.

Uso: ./ferramentas/tela-qemu.py [--comando "sergra -bolsh"] [--espera 8]
                               [--saida tela.png]
"""

import argparse
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
IMAGEM = os.path.join(RAIZ, "BoLinux.img")
BOINICIAR = os.path.join(RAIZ, "BoIniciar", "bin", "BoIniciar.efi")
DISCO_EXTRA = os.path.join(RAIZ, "disco-instalacao.img")
OVMF_CODIGO = "/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARIAVEIS_PADRAO = "/usr/share/OVMF/OVMF_VARS_4M.fd"


def ler_ppm(caminho):
    """Lê um PPM P6 e devolve (largura, altura, dados RGB)."""
    with open(caminho, "rb") as f:
        dados = f.read()
    partes = dados.split(b"\n", 3)
    if partes[0] != b"P6":
        raise ValueError("formato não P6: %r" % partes[0])
    largura, altura = map(int, partes[1].split())
    maximo = int(partes[2])
    if maximo != 255:
        raise ValueError("profundidade não suportada: %d" % maximo)
    return largura, altura, partes[3]


def gravar_png(caminho, largura, altura, rgb):
    """Grava um PNG RGB a partir dos pixels."""
    linhas = b"".join(b"\x00" + rgb[y * largura * 3:(y + 1) * largura * 3]
                     for y in range(altura))

    def bloco(tipo, dados):
        return (struct.pack(">I", len(dados)) + tipo + dados +
                struct.pack(">I", zlib.crc32(tipo + dados) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n" +
           bloco(b"IHDR", struct.pack(">IIBBBBB", largura, altura, 8, 2, 0, 0, 0)) +
           bloco(b"IDAT", zlib.compress(linhas)) +
           bloco(b"IEND", b""))
    with open(caminho, "wb") as f:
        f.write(png)


def analisar(largura, altura, rgb):
    """Resume o conteúdo da tela: cores e caixa do que não é preto."""
    cores = {}
    x0, y0, x1, y1 = largura, altura, -1, -1
    for y in range(altura):
        for x in range(largura):
            i = (y * largura + x) * 3
            cor = (rgb[i], rgb[i + 1], rgb[i + 2])
            cores[cor] = cores.get(cor, 0) + 1
            if cor != (0, 0, 0):
                if x < x0:
                    x0 = x
                if y < y0:
                    y0 = y
                if x > x1:
                    x1 = x
                if y > y1:
                    y1 = y

    print("tela: %dx%d" % (largura, altura))
    print("cores distintas: %d" % len(cores))
    for cor, quantidade in sorted(cores.items(), key=lambda par: -par[1])[:10]:
        print("  #%02X%02X%02X: %d px" % (cor[0], cor[1], cor[2], quantidade))

    if x1 < 0:
        print("área não preta: NENHUMA (tela toda preta)")
    else:
        print("área não preta: x %d..%d, y %d..%d (%dx%d)" %
              (x0, x1, y0, y1, x1 - x0 + 1, y1 - y0 + 1))
    return len(cores), x1 >= 0


def conectar(caminho, limite=15.0):
    """Conecta ao socket Unix esperando o QEMU criá-lo."""
    fim = time.time() + limite
    while time.time() < fim:
        try:
            s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            s.connect(caminho)
            return s
        except OSError:
            s.close()
            time.sleep(0.1)
    raise TimeoutError("socket não apareceu: %s" % caminho)


def esperar(sock, alvo, limite=60.0):
    """Lê do socket até ver "alvo" (bytes)."""
    dados = b""
    fim = time.time() + limite
    sock.settimeout(0.5)
    while time.time() < fim:
        if alvo in dados:
            return dados
        try:
            pedaco = sock.recv(4096)
        except socket.timeout:
            continue
        if not pedaco:
            break
        dados += pedaco
    raise TimeoutError("não vi %r; recebido: %r" % (alvo, dados[-400:]))


def principal():
    ap = argparse.ArgumentParser(description="Captura a tela do BoLinux no QEMU.")
    ap.add_argument("--comando", default="sergra -bolsh",
                    help="comando digitado no bolsh antes da captura")
    ap.add_argument("--espera", type=float, default=8.0,
                    help="segundos entre o comando e a captura")
    ap.add_argument("--saida", default=None, help="arquivo PNG (opcional)")
    ap.add_argument("--saida-antes", default=None,
                    help="PNG antes dos comandos do monitor (opcional)")
    ap.add_argument("--monitor", action="append", default=[],
                    help="comando enviado ao monitor do QEMU antes da "
                         "captura final (pode repetir; ex.: 'mouse_move 40 20')")
    ap.add_argument("--roteiro", default=None,
                    help="sequência separada por ';' de comandos do monitor "
                         "e 'captura:<arquivo.png>' para salvar a tela no "
                         "meio (dispensa a captura final)")
    ap.add_argument("--boot", type=float, default=90.0,
                    help="limite para o shell aparecer")
    args = ap.parse_args()

    if not os.path.isfile(IMAGEM):
        sys.exit("falta %s: rode ./compilar.sh primeiro" % IMAGEM)

    temporario = tempfile.mkdtemp(prefix="bolinux-tela-")
    serial_sock = os.path.join(temporario, "serial.sock")
    monitor_sock = os.path.join(temporario, "monitor.sock")
    ppm = os.path.join(temporario, "tela.ppm")
    variaveis = os.path.join(temporario, "OVMF_VARS.fd")

    # Roda sobre uma cópia da imagem: o original (e um QEMU já aberto nele)
    # nunca é tocado.
    imagem = os.path.join(temporario, "BoLinux.img")
    shutil.copyfile(IMAGEM, imagem)
    disco_extra = os.path.join(temporario, "disco-teste.img")
    with open(disco_extra, "wb") as disco:
        disco.truncate(1 << 30)

    with open(OVMF_VARIAVEIS_PADRAO, "rb") as origem, \
            open(variaveis, "wb") as destino:
        destino.write(origem.read())

    comando = [
        "qemu-system-x86_64",
        "-m", "256M",
        "-drive", "if=pflash,format=raw,readonly=on,file=" + OVMF_CODIGO,
        "-drive", "if=pflash,format=raw,file=" + variaveis,
        "-kernel", BOINICIAR,
        "-drive", "file=%s,format=raw,if=ide,index=0" % imagem,
        "-drive", "file=%s,format=raw,if=ide,index=1" % disco_extra,
        "-nic", "user,model=e1000",
        "-display", "none",
        "-serial", "unix:%s,server,nowait" % serial_sock,
        "-monitor", "unix:%s,server,nowait" % monitor_sock,
        "-no-reboot",
    ]

    processo = subprocess.Popen(comando, stdout=subprocess.DEVNULL,
                                stderr=subprocess.STDOUT)
    try:
        serial = conectar(serial_sock)
        esperar(serial, b"BoLinux:/#", args.boot)
        print("shell pronto; enviando: %s" % args.comando)
        serial.sendall(args.comando.encode() + b"\n")
        time.sleep(args.espera)

        monitor = conectar(monitor_sock)
        monitor.settimeout(0.5)

        if args.roteiro:
            for passo in args.roteiro.split(";"):
                passo = passo.strip()
                if not passo:
                    continue
                if passo.startswith("captura:"):
                    nome = passo.split(":", 1)[1].strip()
                    ppm_passo = nome + ".ppm"
                    monitor.sendall(("screendump " + ppm_passo + "\n").encode())
                    time.sleep(1.2)
                    if not os.path.isfile(ppm_passo):
                        print("captura falhou:", nome)
                        continue
                    largura_p, altura_p, rgb_p = ler_ppm(ppm_passo)
                    print("--- captura:", os.path.basename(nome), "---")
                    analisar(largura_p, altura_p, rgb_p)
                    if nome.endswith(".png"):
                        gravar_png(nome, largura_p, altura_p, rgb_p)
                else:
                    monitor.sendall(passo.encode() + b"\n")
                    time.sleep(0.6)

            monitor.close()
            serial.close()
            return

        if args.saida_antes:
            antes = ppm + ".antes.ppm"
            monitor.sendall(("screendump " + antes + "\n").encode())
            time.sleep(1.0)
        else:
            antes = None

        monitor.settimeout(0.5)
        for comando_monitor in args.monitor:
            print("monitor: %s" % comando_monitor)
            monitor.sendall(comando_monitor.encode() + b"\n")
            time.sleep(0.6)
            try:
                resposta = monitor.recv(4096)
                if resposta.strip():
                    print("  resposta: %r" % resposta)
            except socket.timeout:
                pass

        monitor.sendall(("screendump " + ppm + "\n").encode())
        time.sleep(1.5)

        # Últimas mensagens do sistema no console serial (diagnóstico).
        serial.settimeout(0.3)
        saida = b""
        try:
            while True:
                pedaco = serial.recv(4096)
                if not pedaco:
                    break
                saida += pedaco
        except socket.timeout:
            pass
        if saida:
            print("--- serial (final) ---")
            print(saida.decode("utf-8", "replace")[-1200:])

        monitor.close()
        serial.close()

        if antes and args.saida_antes and os.path.isfile(antes):
            largura_antes, altura_antes, rgb_antes = ler_ppm(antes)
            print("--- antes ---")
            analisar(largura_antes, altura_antes, rgb_antes)
            gravar_png(args.saida_antes, largura_antes, altura_antes, rgb_antes)
    finally:
        processo.terminate()
        try:
            processo.wait(timeout=5)
        except subprocess.TimeoutExpired:
            processo.kill()

    if not os.path.isfile(ppm):
        sys.exit("o QEMU não gerou a captura (screendump indisponível?)")

    largura, altura, rgb = ler_ppm(ppm)
    cores, tem_conteudo = analisar(largura, altura, rgb)

    if args.saida:
        gravar_png(args.saida, largura, altura, rgb)
        print("PNG: %s" % args.saida)

    # Código de saída: 0 quando há conteúdo na tela.
    sys.exit(0 if tem_conteudo else 1)


if __name__ == "__main__":
    principal()
