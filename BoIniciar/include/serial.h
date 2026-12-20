/* BoIniciar - console serial (COM1) para texto e diagnóstico. */
#ifndef BOINICIAR_SERIAL_H
#define BOINICIAR_SERIAL_H

void serial_iniciar(void);
void serial_escrever(char c);
void serial_imprimir(const char *texto);
/* Lê um byte da serial sem bloquear; retorna -1 quando não há dado. */
int  serial_ler_bruto(void);

#endif
