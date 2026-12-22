# libcompositor - combinação de superfícies

Pilha de camadas (superfícies com posição, ordem e opacidade) sobre um
destino, compondo apenas a região danificada - a área que mudou desde a
última composição. É o mecanismo de composição do servidor gráfico sergra,
que desenha o diálogo em superfície própria e o compõe sobre a tela.

## API (`sistema/biblioteca/compositor.h`)

- `compositor_iniciar` - destino e cor de fundo
- `compositor_adicionar` / `compositor_remover` / `compositor_mover` /
  `compositor_elevar` - gerenciamento das camadas
- `compositor_danificar` / `compositor_danificar_tudo` - região a refazer
- `compositor_compor` - fundo + camadas de baixo para cima, com mistura alfa

## Testes

`testes/teste_compositor.c`: sobreposição com transparência, ordem das
camadas, dano ao mover, elevar, remover e opacidade global.
