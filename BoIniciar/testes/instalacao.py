#!/usr/bin/env python3
"""Teste de integração da instalação (boinstall) no QEMU.

Inicia o BoLinux ao vivo com um disco de destino descartável, espera o
shell no console serial, executa "boinstall --automatico /dev/sdb",
confere o disco instalado e inicia o sistema instalado.

O disco-instalacao.img do projeto NÃO é tocado: o teste usa imagens
temporárias em /tmp.

Uso: BoIniciar/testes/instalacao.py   (após ./compilar.sh)
"""
import os
import select
import subprocess
import sys
import time

RAIZ = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
LIVE = "/tmp/live-teste.img"
ALVO = "/tmp/instalacao-teste.img"
OVMF_CODIGO = "/usr/share/OVMF/OVMF_CODE_4M.fd"
OVMF_VARIAVEIS = "/usr/share/OVMF/OVMF_VARS_4M.fd"
VARIAVEIS = "/tmp/vars-instalacao-teste.fd"


def ler_ate(processo, estado, marca, limite):
    fim = time.time() + limite
    while time.time() < fim:
        prontos, _, _ = select.select([processo.stdout], [], [], 0.5)
        if not prontos:
            continue
        dados = os.read(processo.stdout.fileno(), 4096)
        if not dados:
            break
        estado["saida"] += dados
        if marca in estado["saida"]:
            return True
    return False


def iniciar_qemu(discos):
    comando = [
        "qemu-system-x86_64", "-m", "256M",
        "-drive", "if=pflash,format=raw,readonly=on,file=" + OVMF_CODIGO,
        "-drive", "if=pflash,format=raw,file=" + VARIAVEIS,
        "-kernel", RAIZ + "/BoIniciar/bin/BoIniciar.efi",
    ]
    for indice, disco in enumerate(discos):
        comando += ["-drive", "file=%s,format=raw,if=ide,index=%d" %
                    (disco, indice)]
    comando += ["-display", "none", "-serial", "stdio", "-monitor", "none",
                "-no-reboot"]
    return subprocess.Popen(comando, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def parar(processo):
    processo.kill()
    processo.wait()


def main():
    if not os.path.exists(RAIZ + "/BoLinux.img"):
        print("Falta BoLinux.img - execute ./compilar.sh primeiro.")
        return 1

    subprocess.run(["cp", "-f", RAIZ + "/BoLinux.img", LIVE], check=True)
    subprocess.run(["truncate", "-s", "96M", ALVO], check=True)
    subprocess.run(["cp", "-f", OVMF_VARIAVEIS, VARIAVEIS], check=True)

    # 1. Instala o BoLinux no disco descartável.
    processo = iniciar_qemu([LIVE, ALVO])
    estado = {"saida": b""}
    try:
        if not ler_ate(processo, estado, b"BoLinux:/#", 90):
            print("FALHA: o shell não apareceu")
            return 1
        estado["saida"] = b""
        processo.stdin.write(b"boinstall --automatico /dev/sdb\n")
        processo.stdin.flush()
        if not ler_ate(processo, estado, b"Instala", 240):
            print("FALHA: a instalação não concluiu")
            return 1
        if b"ERRO" in estado["saida"]:
            print("FALHA: o instalador relatou um erro")
            return 1
        if not ler_ate(processo, estado, b"sucesso", 60):
            print("FALHA: sem confirmação de sucesso")
            return 1
        print("  [ OK ] boinstall concluiu a instalação")
    finally:
        parar(processo)

    # 2. Confere a ESP e o UltraFS instalado na segunda partição
    #    (1 MiB de área inicial + 16 MiB de ESP).
    esp = subprocess.run(
        ["mdir", "-i", ALVO + "@@1048576", "::/EFI/BOOT/BOOTX64.EFI"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if esp.returncode != 0:
        print("FALHA: ESP sem /EFI/BOOT/BOOTX64.EFI")
        return 1
    print("  [ OK ] ESP com /EFI/BOOT/BOOTX64.EFI")

    deslocamento = str(17 * 1024 * 1024)
    if subprocess.run([RAIZ + "/UltraFS/bin/fsck.ultrafs",
                       "--deslocamento", deslocamento, ALVO],
                      stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0:
        print("FALHA: fsck do sistema instalado")
        return 1
    print("  [ OK ] UltraFS instalado consistente")
    config = subprocess.run([RAIZ + "/UltraFS/bin/ultrafs",
                             "--deslocamento", deslocamento, "cat", ALVO,
                             "/inicio/boiniciar.conf"],
                            capture_output=True).stdout
    if b"root=/dev/sdb2" not in config or b" rw " not in config:
        print("FALHA: boiniciar.conf não ajustado para a partição instalada")
        return 1
    print("  [ OK ] configuração ajustada (root=/dev/sdb2, rw)")

    # 3. Inicia o sistema instalado.
    subprocess.run(["cp", "-f", OVMF_VARIAVEIS, VARIAVEIS], check=True)
    processo = iniciar_qemu([ALVO])
    estado = {"saida": b""}
    try:
        if not ler_ate(processo, estado, b"BoLinux:/#", 120):
            print("FALHA: o sistema instalado não chegou ao shell")
            return 1
        print("  [ OK ] sistema instalado iniciou até o shell")
    finally:
        parar(processo)

    print("TESTE DE INSTALAÇÃO PASSOU")
    return 0


if __name__ == "__main__":
    sys.exit(main())
