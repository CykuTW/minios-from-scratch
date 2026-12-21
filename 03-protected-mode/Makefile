# 第 3 章 Makefile
#   make / make run / make run-curses / make clean

BUILD := build
QEMU  := qemu-system-x86_64
QFLAGS := -drive format=raw,file=$(BUILD)/os.img

all: $(BUILD)/os.img

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/boot.bin: boot.asm | $(BUILD)
	nasm -f bin $< -o $@

$(BUILD)/loader.bin: loader.asm | $(BUILD)
	nasm -f bin $< -o $@

# 磁碟映像檔 = boot（LBA 0）+ loader（LBA 1~4）
$(BUILD)/os.img: $(BUILD)/boot.bin $(BUILD)/loader.bin
	cat $^ > $@

# 沒有圖形環境（例如 SSH 連線、純文字終端機）時，自動改用終端機文字畫面
# curses 模式下按 Esc 再按 2 進入 QEMU 監控台，輸入 quit 離開
ifeq ($(DISPLAY)$(WAYLAND_DISPLAY),)
QDISPLAY := -display curses
endif

run: all
	$(QEMU) $(QFLAGS) $(QDISPLAY)

run-curses: all
	$(QEMU) $(QFLAGS) -display curses

clean:
	rm -rf $(BUILD)

.PHONY: all run run-curses clean
