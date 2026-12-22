# libgrafica - DRM/KMS: a tela do BoLinux

Mecanismo principal de vídeo. Fala com o DRM do kernel (`/dev/dri/card0`
via ioctls) para: detectar a GPU, escolher o monitor conectado e o modo
preferido, criar buffers (`CREATE_DUMB`), apresentar por troca de página
(`PAGE_FLIP` com evento de vblank) e restaurar o modo original ao sair.
Cartões virtuais (`vkms`) e placas sem monitor são descartados na escolha.

O desenho acontece numa superfície sombra ARGB8888; só a região alterada
vai ao vídeo. Sem DRM, cai para o framebuffer `/dev/fb0` (fbdev) - a
alternativa de compatibilidade do BoLinux anterior.

A UAPI mínima do DRM fica em `../nucleo/drm-uapi.h` (só os tipos da
interface; a lógica é toda do projeto).

## API (`sistema/biblioteca/grafica.h`)

- `grafica_ligar` / `grafica_desligar` - DRM/KMS (ou fbdev)
- `grafica_pintar_preto` / `grafica_fechar_tela`
- `grafica_largura` / `grafica_altura`
- `grafica_ponto` / `grafica_retangulo` / `grafica_bolinha` /
  `grafica_copiar` / `grafica_obter_ponto`
- `grafica_apresentar` / `grafica_marcar_dano`
- `grafica_video` / `grafica_driver` / `grafica_total_monitores` /
  `grafica_monitor`
- `grafica_superficie` / `grafica_definir_destino` - desenho em outra
  superfície com deslocamento

## Testes

`testes/teste_grafica.c` no host (falha segura sem vídeo e desenho em
superfície com deslocamento). O caminho DRM/KMS completo é testado no QEMU:
`ferramentas/tela-qemu.py` captura a tela real e confere os pixels.
