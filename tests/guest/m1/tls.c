// TLS: initial-exec (R_ARM_TLS_TPOFF32) and general-dynamic (DTPMOD32/DTPOFF32 + __tls_get_addr).
__thread int tls_ie __attribute__((tls_model("initial-exec"))) = 7;
__thread int tls_zero[4] __attribute__((tls_model("initial-exec")));      // .tbss
__thread int tls_gd __attribute__((tls_model("global-dynamic"))) = 9;

int get_tls_ie(void) { return tls_ie; }
void set_tls_ie(int v) { tls_ie = v; }
int get_tls_gd(void) { return tls_gd; }
void set_tls_gd(int v) { tls_gd = v; }
int tls_zero_sum(void) { return tls_zero[0] + tls_zero[1] + tls_zero[2] + tls_zero[3]; }
void tls_zero_set(int v) { tls_zero[2] = v; }
