# UltraFS - ferramentas de linha de comando

As ferramentas usam o mesmo núcleo do driver e funcionam em arquivos de
imagem ou dispositivos de bloco. Rode como root para acessar dispositivos.

## mkfs.ultrafs

Formata (apaga) o alvo.

```
mkfs.ultrafs [-L rotulo] [-J blocos_journal] [-s blocos] [-q] alvo
```

- `-L` rótulo do volume;
- `-J` tamanho do journal em blocos (padrão 128 para volumes ≥ 8 MiB);
- `-s` tamanho do volume em blocos de 4096 bytes (ajusta o arquivo);
- `-q` silencioso.

```bash
truncate -s 32M disco.ufs
./bin/mkfs.ultrafs -L BOLINUX disco.ufs
```

## ultrafs

Ferramenta multifunção:

```bash
ultrafs info    alvo
ultrafs ls      [-l] [-R] alvo [caminho]
ultrafs cat     alvo caminho
ultrafs stat    alvo caminho
ultrafs tree    alvo [caminho] [profundidade]
ultrafs mkdir   [-p] alvo caminho
ultrafs rm      [-r] alvo caminho
ultrafs chmod   alvo caminho modo_octal
ultrafs gravar  alvo arquivo_host destino
ultrafs extrair alvo caminho arquivo_host
ultrafs popular alvo diretório_host destino
```

`popular` copia uma árvore inteira do hospedeiro preservando permissões e
symlinks - é o que a compilação do BoLinux usa para montar a imagem.

## fsck.ultrafs

```
fsck.ultrafs [-n] [--corrigir] [--reproduzir-journal] [-v] alvo
```

- verifica superbloco (e cópia), geometria, CRC de inodes/diretórios/índices,
  extensões (limites e sobreposição), entradas de diretório, contagem de
  ligações e o bitmap;
- `--reproduzir-journal` aplica o journal antes;
- `--corrigir` religa órfãos em `/perdidos`, corrige ligações, contagens e
  regrava o bitmap.

Códigos de saída: `0` limpo, `1` corrigido, `4` problemas não corrigidos.

## ultrafs-expandir

```
ultrafs-expandir [--exato] [--blocos N] [-v] alvo
```

- sem opções: cresce até o tamanho do arquivo/dispositivo (usado na instalação
  em disco físico);
- `--blocos N`: tamanho em blocos;
- `--exato`: encolhe até o último bloco usado (usado ao gerar BoLinux.img para
  não sobrar espaço vazio).

O volume precisa estar desmontado.

## Exemplo completo

```bash
truncate -s 64M teste.ufs
./bin/mkfs.ultrafs teste.ufs
./bin/ultrafs mkdir -p teste.ufs /boas/vindas
./bin/ultrafs gravar teste.ufs mensagem.txt /boas/vindas/mensagem.txt
./bin/ultrafs cat teste.ufs /boas/vindas/mensagem.txt
./bin/fsck.ultrafs teste.ufs
./bin/ultrafs-expandir --exato teste.ufs
```
