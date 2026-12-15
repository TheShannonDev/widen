// Thumb-2 part: interworking in both directions, a constructor, and a TPIDRURO read.
extern volatile int counter;
int arm_twice(int);

int thumb_twice(int x) { return x * 2; }
int thumb_calls_arm(int x) { return arm_twice(x) + 1000; }   // blx through PLT into ARM code
unsigned read_tp(void) {
  unsigned v;
  __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(v));
  return v;
}
// Runs after the ARM constructor (link order): 105 -> 210.
__attribute__((constructor)) static void ctor_thumb(void) { counter *= 2; }
