# 一次建置 / 清除所有章節。各章也可以單獨進入資料夾執行 make。
CHAPTERS := $(sort $(wildcard [0-9][0-9]-*))

all:
	@for d in $(CHAPTERS); do echo "==> $$d"; $(MAKE) -s -C $$d || exit 1; done

clean:
	@for d in $(CHAPTERS); do $(MAKE) -s -C $$d clean; done

.PHONY: all clean
