/* BoLinux - identificação central da distribuição.
 *
 * Este é o único lugar onde a versão da distribuição é definida.
 * Todo componente (init, bolsh, documentação gerada) usa estes macros.
 */
#ifndef BOLINUX_VERSAO_H
#define BOLINUX_VERSAO_H

#define BOLINUX_NOME       "BoLinux"
#define BOLINUX_VERSAO     "v0.2"
#define BOLINUX_BUILD      "Build 0.15.2026"
#define BOLINUX_IDENTIDADE BOLINUX_NOME " " BOLINUX_VERSAO " " BOLINUX_BUILD

/* Biblioteca do sistema (libbo.bib), instalada em /bib na imagem.
 * Implementação em versao.c. */
const char *bolinux_identidade(void);
const char *bolinux_nome(void);
const char *bolinux_versao(void);
const char *bolinux_build(void);

#endif /* BOLINUX_VERSAO_H */
