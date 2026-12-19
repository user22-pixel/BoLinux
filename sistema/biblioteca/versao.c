/* BoLinux - biblioteca do sistema (libbo.bib).
 *
 * Funções de identidade da distribuição. Este arquivo é compilado para
 * build/bibliotecas/libbo.bib (extensão própria do BoLinux, .bib) e a
 * biblioteca é instalada em /bib dentro do BoLinux.img.
 *
 * Documentação: wiki/estrutura.md e wiki/arquitetura.md
 */
#include "versao.h"

const char *bolinux_identidade(void)
{
    return BOLINUX_IDENTIDADE;
}

const char *bolinux_nome(void)
{
    return BOLINUX_NOME;
}

const char *bolinux_versao(void)
{
    return BOLINUX_VERSAO;
}

const char *bolinux_build(void)
{
    return BOLINUX_BUILD;
}
