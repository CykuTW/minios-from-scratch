Welcome to miniOS!

This file lives in miniFS, a tiny read-only file system.
It was packed into the disk image by tools/mkfs.c when you ran 'make',
and the kernel read it with its own ATA disk driver.

Try these commands:
  ls              list all files
  cat hello.txt   print a file
