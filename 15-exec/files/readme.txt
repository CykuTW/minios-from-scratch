Welcome to miniOS!

This file lives in miniFS, a tiny file system.
It was packed into the disk image by tools/mkfs.c when you ran 'make',
and the kernel reads it with its own ATA disk driver.

Try these commands:
  ls                      list all files
  cat hello.txt           print a file
  write note.txt hi there create (or overwrite) a file
  rm note.txt             delete a file

Files you write are saved to build/os.img and survive a reboot.
