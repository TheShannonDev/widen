// M1 guest library, ARM mode part. Written for this project; exercises relocation kinds.
extern int imp_add(int, int);   // function import  -> R_ARM_JUMP_SLOT
extern int imp_data;            // data import      -> R_ARM_GLOB_DAT
extern int weak_missing __attribute__((weak));  // weak import left unresolved -> 0

int *ptr_to_imp = &imp_data;     // R_ARM_ABS32 against an import
volatile int counter = 5;       // exported data (GOT access); volatile so clang keeps the constructor
static int hidden_val = 11;
const char message[] = "m1 core";
char big_bss[200000];            // zero-filled tail of the RW segment

int arm_twice(int x) { return x * 2; }
int thumb_twice(int x);          // defined in thumb.c
int (*const fn_table[])(int) = {arm_twice, thumb_twice};  // R_ARM_RELATIVE, Thumb bit set on entry 1

int get_counter(void) { return counter; }
int call_add(int a, int b) { return imp_add(a, b); }
int read_imp_direct(void) { return imp_data; }
int read_imp_via_ptr(void) { return *ptr_to_imp; }
int call_via_table(int i, int x) { return fn_table[i](x); }
int get_hidden(void) { return hidden_val; }
int self_call(int x) { return arm_twice(x) + 1; }   // PLT call to an own exported symbol
int weak_is_null(void) { return &weak_missing == 0; }
const char *get_message(void) { return message; }

int bss_roundtrip(void) {
  for (int i = 0; i < (int)sizeof big_bss; ++i) big_bss[i] = (char)i;
  int s = 0;
  for (int i = 0; i < (int)sizeof big_bss; ++i) s += (unsigned char)big_bss[i];
  return s;
}
int bss_is_zero(void) {  // meant to be called before bss_roundtrip
  for (int i = 0; i < (int)sizeof big_bss; ++i) if (big_bss[i]) return 0;
  return 1;
}

__attribute__((constructor)) static void ctor_arm(void) { counter += 100; }
