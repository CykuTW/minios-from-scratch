# =============================================================================
# Makefile（第 15 章：開機程式 + C 語言核心 + shell + 可寫入的 miniFS + 磁碟上的程式）
#
# 注意：在 miniOS 裡寫入的檔案會直接存進 build/os.img，重新 make run 仍會保留；
#       但只要原始碼或 files/ 有變動，os.img 就會重新產生，寫入的檔案也會消失。
#       想從乾淨的狀態開始，可以執行 make reset-disk。
#   make            建置磁碟映像檔 build/os.img
#   make run        用 QEMU（圖形視窗）開機
#   make run-curses 用 QEMU 在終端機內開機（離開：按 Esc 再按 2，輸入 quit）
#   make debug      啟動 QEMU 並等待 GDB 連線（另開終端機執行 make gdb）
#   make clean      清除建置結果
# =============================================================================

BUILD  := build
QEMU   := qemu-system-x86_64
QFLAGS := -m 128M -drive format=raw,file=$(BUILD)/os.img

# 必須與 boot/boot.asm 的 KERNEL_SECTORS 一致
KERNEL_SECTORS := 96

CC := gcc
LD := ld

# 編譯核心用的參數（每一個都很重要）：
#   -ffreestanding          獨立環境：沒有標準函式庫，main 也不是程式進入點
#   -fno-pic -fno-pie       產生固定位址的程式碼（我們自己決定核心在 0x10000）
#   -mno-red-zone           停用 red zone：中斷發生時 CPU 會直接把資料推到堆疊上，
#                           會蓋掉 red zone（堆疊指標下方 128 bytes 的暫存區）
#   -mgeneral-regs-only     不使用 SSE/浮點暫存器（我們沒有初始化它們，也不想在
#                           中斷時保存它們）
#   -fno-stack-protector    堆疊保護需要 libc 的支援
#   -fno-asynchronous-unwind-tables  不產生例外展開表（.eh_frame），縮小體積
CFLAGS := -m64 -std=gnu11 -O2 -Wall -Wextra \
          -ffreestanding -fno-pic -fno-pie -mno-red-zone -mgeneral-regs-only \
          -fno-stack-protector -fno-asynchronous-unwind-tables -g
LDFLAGS := -nostdlib -static -T kernel/linker.ld -z max-page-size=0x1000 --no-warn-rwx-segments

C_SRCS   := $(wildcard kernel/*.c)
ASM_SRCS := $(wildcard kernel/*.asm)
OBJS     := $(patsubst kernel/%.c,$(BUILD)/kernel/%.o,$(C_SRCS)) \
            $(patsubst kernel/%.asm,$(BUILD)/kernel/%.asm.o,$(ASM_SRCS))

all: $(BUILD)/os.img

# ---- 開機程式（純二進位）-----------------------------------------------------
$(BUILD)/boot.bin: boot/boot.asm
	@mkdir -p $(@D)
	nasm -f bin $< -o $@

$(BUILD)/loader.bin: boot/loader.asm
	@mkdir -p $(@D)
	nasm -f bin $< -o $@

# ---- 核心 --------------------------------------------------------------------
$(BUILD)/kernel/%.o: kernel/%.c $(wildcard kernel/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/kernel/%.asm.o: kernel/%.asm
	@mkdir -p $(@D)
	nasm -f elf64 $< -o $@

# 先連結成 ELF（保留符號，方便 GDB 除錯），再轉成純二進位給 MBR 載入
$(BUILD)/kernel.elf: $(OBJS) kernel/linker.ld
	$(LD) $(LDFLAGS) -o $@ $(OBJS)

$(BUILD)/kernel.bin: $(BUILD)/kernel.elf
	objcopy -O binary $< $@
	@size=$$(stat -c %s $@); max=$$(( $(KERNEL_SECTORS) * 512 )); \
	 echo "kernel.bin: $$size / $$max bytes"; \
	 if [ $$size -gt $$max ]; then echo "ERROR: kernel too large"; exit 1; fi

# ---- 使用者程式 ------------------------------------------------------------
# 和核心一樣是獨立環境的 C 程式。所有使用者程式共用 crt0（含可執行檔標頭）與 ulib：
#   shell             連結到 0x40000000，轉成純二進位後由 kernel/user_program.asm 嵌入核心
#   user/programs/*.c 連結到 0x40400000，轉成純二進位後放進檔案系統（第 15 章）
USER_LIB_OBJS := $(BUILD)/user/crt0.asm.o $(BUILD)/user/ulib.o

$(BUILD)/user/%.o: user/%.c user/ulib.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -Iuser -c $< -o $@

$(BUILD)/user/%.asm.o: user/%.asm
	@mkdir -p $(@D)
	nasm -f elf64 $< -o $@

USER_LDFLAGS := -nostdlib -static -z max-page-size=0x1000 --no-warn-rwx-segments

# Shell
$(BUILD)/user/shell.elf: $(USER_LIB_OBJS) $(BUILD)/user/shell.o user/linker.ld
	$(LD) $(USER_LDFLAGS) -T user/linker.ld -o $@ $(USER_LIB_OBJS) $(BUILD)/user/shell.o

$(BUILD)/user/shell.bin: $(BUILD)/user/shell.elf
	objcopy -O binary $< $@

$(BUILD)/kernel/user_program.asm.o: $(BUILD)/user/shell.bin

# 檔案系統中的程式：user/programs/hello.c → build/programs/hello（檔名沒有副檔名）
PROG_NAMES := $(basename $(notdir $(wildcard user/programs/*.c)))
PROG_BINS  := $(addprefix $(BUILD)/programs/,$(PROG_NAMES))

$(BUILD)/programs/%.elf: $(BUILD)/user/programs/%.o $(USER_LIB_OBJS) user/programs/linker.ld
	@mkdir -p $(@D)
	$(LD) $(USER_LDFLAGS) -T user/programs/linker.ld -o $@ $(USER_LIB_OBJS) $<

$(PROG_BINS): $(BUILD)/programs/%: $(BUILD)/programs/%.elf
	objcopy -O binary $< $@

.SECONDARY:

# ---- miniFS 檔案系統映像檔（第 13 章）---------------------------------------
# tools/mkfs.c 是在主機上執行的一般 Linux 程式，用主機的 gcc 正常編譯即可。
# 它把 files/ 裡的所有檔案打包成 build/fs.img。
# 依賴中加上 files 資料夾本身：新增或刪除檔案會改變資料夾的修改時間，觸發重新打包。
FS_FILES := $(sort $(wildcard files/*))

$(BUILD)/mkfs: tools/mkfs.c kernel/fs_format.h
	@mkdir -p $(@D)
	$(CC) -O2 -Wall -o $@ $<

# 第 15 章：除了 files/，也把編譯好的程式放進檔案系統
$(BUILD)/fs.img: $(BUILD)/mkfs files $(FS_FILES) $(PROG_BINS)
	$(BUILD)/mkfs $@ $(FS_FILES) $(PROG_BINS)

# ---- 磁碟映像檔 --------------------------------------------------------------
#   LBA 0       boot.bin
#   LBA 1 ~ 4   loader.bin
#   LBA 5 ~ 100 kernel.bin（補 0 到 KERNEL_SECTORS 個磁區）
#   LBA 128 ~   fs.img（miniFS，必須與 kernel/fs.h 的 FS_START_LBA 一致）
FS_LBA := 128

$(BUILD)/os.img: $(BUILD)/boot.bin $(BUILD)/loader.bin $(BUILD)/kernel.bin $(BUILD)/fs.img
	cat $(BUILD)/boot.bin $(BUILD)/loader.bin $(BUILD)/kernel.bin > $@
	truncate -s $$(( $(FS_LBA) * 512 )) $@
	cat $(BUILD)/fs.img >> $@

# 沒有圖形環境（例如 SSH 連線、純文字終端機）時，自動改用終端機文字畫面
# curses 模式下按 Esc 再按 2 進入 QEMU 監控台，輸入 quit 離開
ifeq ($(DISPLAY)$(WAYLAND_DISPLAY),)
QDISPLAY := -display curses
endif

run: all
	$(QEMU) $(QFLAGS) $(QDISPLAY)

run-curses: all
	$(QEMU) $(QFLAGS) -display curses

debug: all
	$(QEMU) $(QFLAGS) -s -S

gdb:
	gdb $(BUILD)/kernel.elf -ex "target remote :1234" -ex "break kmain" -ex "continue"

reset-disk:
	rm -f $(BUILD)/os.img
	$(MAKE) all

clean:
	rm -rf $(BUILD)

.PHONY: all run run-curses debug gdb clean reset-disk
