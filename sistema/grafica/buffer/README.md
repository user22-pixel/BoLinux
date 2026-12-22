# libbuffer - superfícies de imagem

Fundação de todas as bibliotecas gráficas do BoLinux. Uma superfície é um
retângulo de pixels ARGB8888 (`0xAARRGGBB`) com largura, altura e passo
próprios (`BufferSuperficie`), permitindo desenhar direto em memória do DRM/KMS.

## API (`sistema/biblioteca/buffer.h`)

- `buffer_criar` / `buffer_criar_de_memoria` / `buffer_destruir` - memória
- `buffer_preencher` / `buffer_preencher_retangulo` - preenchimento
- `buffer_obter_pixel` / `buffer_definir_pixel` - acesso com recorte
- `buffer_copiar` - blit com sobreposição segura (`memmove`)
- `buffer_copiar_alfa` - blit com mistura de transparência
- `buffer_misturar` - mistura de uma cor sobre a superfície
- `buffer_recortar` / `buffer_retangulo_juntar` - geometria

## Testes

`make testes` em `sistema/grafica` roda `testes/teste_buffer.c` (alocação,
recorte, cópia sobreposta, transparência e superfície externa).
