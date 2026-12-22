# libtexto - organização, medida e desenho de texto

Junta a libfonte (glifos) e a librender (pixels) para exibir texto UTF-8.

## API (`sistema/biblioteca/texto.h`)

- `texto_decodificar` / `texto_caracteres` - UTF-8, com reserva Latin-1
- `texto_medir` / `texto_medir_limitado`
- `texto_desenhar` / `texto_desenhar_limitado` / `texto_desenhar_glifo`
- `texto_desenhar_multilinha` - linhas separadas por `\n`
- `texto_desenhar_quebrado` - quebra em espaços dentro de uma largura
- `texto_desenhar_centralizado`

## Testes

`testes/teste_texto.c`: decodificação UTF-8 (1 a 4 bytes e sequência
truncada), medida, desenho com limite, multilinha, quebra e centralização.
