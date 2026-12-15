// Library with a text relocation: non-PIC ARM code that loads absolute addresses from a literal pool
// inside the executable segment, linked with -z notext, so the dynamic section has DT_TEXTREL and
// R_ARM_ABS32 relocations that target code pages. The loader applies them before the final page
// protections, so such libraries load and run.
int g_counter;
int bump(void) { return ++g_counter; }
int (*volatile fp)(void) = bump;
int call_abs(void) { int r = fp(); return r * 10 + g_counter; }
