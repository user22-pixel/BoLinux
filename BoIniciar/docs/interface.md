# BoIniciar - interface

## O menu

A interface reproduz o menu clássico do SYSLINUX (`menu.c32`):

- tela de texto de 80x25, com a fonte 8x16 do console e a paleta VGA;
- caixa azul com moldura, começando na coluna 11 e com 60 colunas;
- título centralizado em ciano claro na segunda linha da caixa;
- entradas em branco; entrada desativada em cinza escuro; entrada
  selecionada com barra branca (texto preto);
- até 12 entradas visíveis;
- teclas: setas, Page Up/Down, Home/End navegam; Enter inicia a entrada
  selecionada; Esc e demais teclas são ignorados (NOESCAPE).

A contagem é absoluta (equivalente ao `TOTALTIMEOUT` do SYSLINUX): nenhuma
tecla a cancela, e ela não aparece na tela. Ao chegar a zero, a entrada
padrão é iniciada.

Na tela aparece somente o menu (caixa azul). Mensagens de diagnóstico vão
para a serial e para o `BOINICIAR.LOG` na ESP; só uma falha exibe algo na
tela, com a mensagem e o código de erro.

## Arquivo de configuração

`/inicio/boiniciar.conf`, no UltraFS, em formato simples:

```ini
# globais
titulo = BoLinux          # título do menu (padrão: BoLinux)
tempo = 3                 # segundos de contagem (0 = sem contagem)
padrao = 1                # índice da entrada iniciada na contagem
menu = sim                # nao = inicia a entrada padrão direto

[entrada]                 # uma seção por entrada
rotulo = BoLinux v0.2 Build 0.17.2026
desativada = sim          # aparece, mas não pode ser iniciada

[entrada]
oculta = sim              # não aparece no menu
kernel = /inicio/vmlinuz
linha = console=tty0 console=ttyS0,115200 quiet loglevel=3 root=/dev/sda \
        rootfstype=ultrafs ro rootwait=15 ip=dhcp init=/iniciar
```

Quando o UltraFS está numa partição, o `root=` da linha é substituído por
`root=PARTUUID=<partição>` em tempo de execução (um `root=PARTUUID=` já
escrito no arquivo é respeitado).

Chaves aceitas: `titulo`, `tempo`, `padrao`, `menu` (globais) e `rotulo`,
`kernel`, `linha`, `oculta`, `desativada` (por entrada). Valores booleanos:
`sim`/`nao`, `1`/`0`, `true`/`false`, `yes`/`no`. Linhas iniciadas por `#`
ou `;` são comentários.

Sem o arquivo, vale a configuração padrão: uma entrada `BoLinux` que inicia
`/inicio/vmlinuz` com a linha de comando tradicional.

## Cores

| Elemento | Atributo VGA |
|---|---|
| Fundo da tela | branco sobre preto |
| Moldura/caixa | preto sobre azul |
| Título | ciano claro sobre azul |
| Entrada normal | branco sobre azul |
| Entrada desativada | cinza escuro sobre azul |
| Entrada selecionada | preto sobre cinza claro |
