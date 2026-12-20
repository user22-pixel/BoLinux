/* BoIniciar - log de diagnóstico na ESP (arquivo BOINICIAR.LOG na raiz).
 *
 * Serve para investigar travamentos em hardware real, onde a tela pode não
 * mostrar o ponto exato: cada etapa é gravada e sincronizada no arquivo.
 * Sem sistema de arquivos acessível (ex.: QEMU com -kernel), o log é no-op.
 */
#ifndef BOINICIAR_LOG_H
#define BOINICIAR_LOG_H

/* Abre (ou cria) o log na ESP. Falhas silenciosas: o boot continua. */
void log_iniciar(void);

/* Acrescenta uma linha ao log, se ele estiver aberto. */
void log_escrever(const char *texto);

#endif
