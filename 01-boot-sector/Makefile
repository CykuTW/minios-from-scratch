# 第 1 章 Makefile
#   make            建置磁碟映像檔 build/os.img
#   make run        用 QEMU（圖形視窗）開機
#   make run-curses 用 QEMU 在終端機內開機（離開：按 Esc 再按 2，輸入 quit）
#   make clean      清除建置結果

BUILD := build
QEMU  := qemu-system-x86_64
QFLAGS := -drive format=raw,file=$(BUILD)/os.img

all: $(BUILD)/os.img

$(BUILD):
	mkdir -p $(BUILD)

# 這一章整個「作業系統」就只有一個 512 bytes 的開機磁區
$(BUILD)/os.img: boot.asm | $(BUILD)
	nasm -f bin boot.asm -o $@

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
