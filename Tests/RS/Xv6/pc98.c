// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// PC-98 text VRAM, unshifted keys and legacy PIC. The console and APIC
// drivers in xv6 keep their original locking and interrupt paths.
#include "types.h"
#include "defs.h"
#include "memlayout.h"
#include "x86.h"
#include "traps.h"

void picinit(void)
{
  outb(0x02, 0xff);
  outb(0x0a, 0xff);
  if (lapic)
    return;
  // Single-processor board. Route the master PIC to xv6's interrupt
  // gates. IRQ 7 cascades to the masked slave. Only allow IRQ 0 and 1.
  outb(0x00, 0x11);
  outb(0x02, T_IRQ0);
  outb(0x02, 0x80);
  outb(0x02, 0x01);
  outb(0x77, 0x36);
  outb(0x71, 0);
  outb(0x71, 0x60);  // 2.4576 MHz / 24576 = 100 Hz
  outb(0x02, 0xfc);
}

static int
readkey(void)
{
  static const char basic[] = "\0331234567890-^\\\b\t"
                              "qwertyuiop@[\nasdfghjkl;:]zxcvbnm,./_ ";
  if (!(inb(0x43) & 2))
    return -1;
  unsigned code = inb(0x41);
  if (code >= 128)
    return 0;
  if (code >= sizeof(basic))
    return 0;
  return basic[code];
}

void kbdintr(void) { consoleintr(readkey); }

// Retain the boot and test transcript in a reserved low memory page
// pair so the host can check it even once the screen has scrolled.
void uartinit(void) {}
void uartintr(void) {}
void uartputc(int ch)
{
  volatile uint *n = P2V(0x19008);
  volatile char *log = P2V(0x1a000);
  if (*n < 8191) {
    log[*n] = ch;
    ++*n;
  }
}

void pc98putc(int c)
{
  static unsigned pos;
  ushort *text = P2V(0xa0000);
  if (c == '\n') pos += 80 - pos % 80;
  else if (c == 0x100) {
    if (pos) text[--pos] = ' ';
  } else text[pos++] = (uchar)c;
  if (pos >= 25 * 80) {
    memmove(text, text + 80, 24 * 80 * sizeof(*text));
    pos -= 80;
    for (int i = 24 * 80; i < 25 * 80; i++) text[i] = ' ';
  }
}
