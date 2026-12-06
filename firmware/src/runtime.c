/* ST GCC startup calls the C library constructor hook. No C++ constructors or
 * dynamic allocation are used; these hooks satisfy the bare-metal nano CRT. */
void _init(void) { }
void _fini(void) { }
