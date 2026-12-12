#ifndef _FNS_RECOVERY_H_
#define _FNS_RECOVERY_H_

#include <utils/types.h>

// Executa o recuperador offline de migracao CNX <-> Kefir (acessivel pelo menu Payloads do Hekate).
// Valida journal dual (A/B com seq + SHA-256), plan.tsv (SHA-256 + allowlist + caminhos protegidos)
// e backup verificado antes de modificar qualquer arquivo no microSD.
// Retorna 0 para voltar ao Hekate normalmente.
int fns_recovery_main(void);

#endif
