// Start-up code for the 32-bit PC test build: the system has the 32-bit C library but not its start files.
extern int main(int, char **, char **);
extern int __libc_start_main(int (*)(int, char **, char **), int, char **, void (*)(void), void (*)(void),
                             void (*)(void), void *);

__attribute__((used)) static void start(int *sp) {
    __libc_start_main(main, *sp, (char **)(sp + 1), 0, 0, 0, sp);
}

__asm__(".globl _start\n_start:\n xor %ebp, %ebp\n mov %esp, %eax\n and $-16, %esp\n sub $12, %esp\n push %eax\n"
        " call start\n hlt\n");
