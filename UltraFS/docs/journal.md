# UltraFS - journal

O UltraFS usa um journal circular próprio (write-ahead log) para manter a
integridade dos metadados em caso de queda de energia ou desligamento
inesperado.

## Modelo

Journaling de **metadados no modo ordenado**:

1. Dados de arquivos são gravados diretamente nos blocos de dados.
2. Toda alteração de metadados (inodes, bitmap, diretórios, índices) passa
   por uma transação.
3. Só depois da confirmação a transação é aplicada (checkpoint).

Assim, nunca existe metadado apontando para dados que não chegaram ao disco.

## Estrutura de uma transação

Ocupa blocos consecutivos dentro da área do journal:

```
[cabeçalho "UJRN"][cópia 1][cópia 2]...[cópia N][confirmação "UJCM"]
```

- **Cabeçalho**: sequência (`seq`), número de blocos e a lista dos blocos de
  destino de cada cópia. CRC32C próprio.
- **Cópias**: o conteúdo completo que substituirá cada bloco de destino.
- **Confirmação**: gravada somente depois que todas as cópias chegaram ao
  meio físico. Contém `seq`, quantidade e CRC32C.

## Fluxo de confirmação

1. Escreve cabeçalho, cópias e confirmação no journal.
2. `fsync`/sincronização física.
3. Aplica cada cópia no bloco de destino (checkpoint).
4. Atualiza o superbloco com `seq_journal` (a última transação aplicada) e a
   posição de rotação do journal.
5. Nova sincronização.

## Recuperação

Ao montar o volume (no kernel) ou ao rodar `fsck.ultrafs
--reproduzir-journal`, a área inteira do journal é varrida:

1. Cabeçalhos válidos com confirmação válida viram transações encontradas.
2. Elas são ordenadas por `seq`.
3. Todas com `seq > seq_journal` do superbloco são reaplicadas em ordem.

A aplicação é **idempotente**: reaplicar uma transação já aplicada produz o
mesmo resultado. Uma queda entre o checkpoint e a atualização do superbloco
é, portanto, inofensiva.

## Reciclagem

O journal é circular. Uma transação nova pode sobrescrever transações
antigas porque todas as anteriores já foram aplicadas (checkpoint) antes de
o espaço ser reaproveitado. O campo `seq` sempre cresce, então a comparação
com o checkpoint continua correta mesmo com blocos antigos espalhados pela
área.

## Limites

- O tamanho máximo de uma transação é `blocos_journal - 2`.
- O padrão é 128 blocos (512 KiB) para volumes com 8 MiB ou mais.

O teste `testes/teste_journal.c` simula exatamente uma queda no meio do
checkpoint: o hospedeiro para de aceitar escritas depois da confirmação e a
recuperação precisa aplicar a transação pendente ao reabrir.
