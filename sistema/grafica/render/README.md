# librender - rasterização 2D

Desenha as primitivas gráficas em uma superfície da libbuffer, sempre através
de um contexto `Render` com destino, cor e retângulo de recorte.

## API (`sistema/biblioteca/render.h`)

- `render_iniciar` / `render_recortar` / `render_sem_recorte` / `render_cor`
- `render_ponto` - pixel com mistura alfa
- `render_linha` - Bresenham
- `render_retangulo` / `render_retangulo_contorno` / `render_retangulo_arredondado`
- `render_circulo` / `render_circulo_contorno` / `render_elipse`
- `render_poligono` - preenchimento por varredura (regra par-ímpar)
- `render_gradiente_vertical` / `render_gradiente_horizontal`
- `render_imagem` / `render_imagem_escalada`

## Testes

`testes/teste_render.c`: cada primitiva desenhada e conferida pixel a pixel,
recorte e transparência.
