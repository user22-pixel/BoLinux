# libaceleracao - recursos gráficos do sistema

Descobre o que o hardware e os drivers oferecem (DRM/KMS presente, GPU com nó
de renderização, buffers simples, troca de página, atomic modesetting) e
informa o driver em uso: `i915`, `amdgpu`, `nouveau`, `bochs-drm`,
`virtio_gpu`... A renderização por software é sempre reportada como
disponível.

A apresentação da imagem final usa o scanout da GPU via KMS (troca de
página). Aceleração 3D/compute exigiria um driver de GPU no espaço de
usuário, fora do escopo - a estrutura reporta essa capacidade à parte.

## API (`sistema/biblioteca/aceleracao.h`)

- `aceleracao_detectar` - consulta o cartão DRM e o nó de renderização
- `aceleracao_driver` / `aceleracao_resumo` - identificação legível
- `aceleracao_tem_scanout` - há caminho de hardware para exibir

## Testes

`testes/teste_aceleracao.c`: sem DRM continua com software disponível;
caminhos padrão não derrubam o processo.
