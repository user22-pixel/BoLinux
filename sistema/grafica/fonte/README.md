# libfonte - carregamento e interpretação de fontes

Lê fontes de console de bitmap e monta o mapa unicode→glifo. Formatos:
PSF1 e PSF2 (padrão do Linux), de arquivo ou memória, e a fonte do console do
kernel por KDFONTOP/GIO_UNIMAP (a herdada do BoIniciar).

## API (`sistema/biblioteca/fonte.h`)

- `fonte_carregar_psf2` / `fonte_carregar_psf1` / `fonte_carregar_arquivo`
- `fonte_carregar_console` - fonte do console do kernel
- `fonte_destruir`
- `fonte_indice` - code point → glifo (-1 sem glifo)
- `fonte_desenho` - bitmap do glifo (`altura` linhas de `passo` bytes)
- `fonte_largura` / `fonte_altura` / `fonte_altura_linha`

## Testes

`testes/teste_fonte.c`: PSF2 sintética com tabela unicode (`A`, `é`), PSF1,
rejeição de dados inválidos e arquivo inexistente.
