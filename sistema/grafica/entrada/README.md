# libentrada - teclado, mouse e touchpad

Lê os dispositivos de entrada do kernel por evdev (`/dev/input/event*`) e
entrega eventos interpretados: tecla, movimento, botão e roda - além do
mouse legado (`/dev/input/mice`, mousedev) como reserva.

## API (`sistema/biblioteca/entrada.h`)

- `entrada_iniciar` - varre um diretório de dispositivos (no BoLinux,
  `/dis/input`) e classifica cada um (ponteiro, teclado, outro)
- `entrada_abrir_mouse_legado` - mousedev com roda (IMPS/2)
- `entrada_descritores` - descritores para `select`/`poll`
- `entrada_ler` - eventos sem bloquear (`EntradaEvento`)
- `entrada_esperar` - espera por eventos com timeout
- `entrada_encerrar`, `entrada_total`, `entrada_nome`

O mapeamento de teclas (layout US com Shift e AltGr) gera o caractere em
`EntradaEvento.caractere`; teclas especiais chegam pelo código do kernel.

## Testes

`testes/teste_entrada.c`: diretório vazio, mousedev em uma fila (pacotes
IMPS/2 de 4 bytes), movimento, roda e botão.
