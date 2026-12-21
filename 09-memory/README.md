# 第 9 章：記憶體管理 —— 實體頁框配置與分頁對應

## 本章目標

作業系統要知道「有多少記憶體、哪些可以用」，並能動態地分配與回收。本章：

1. 在 loader 中用 BIOS **E820** 取得實體記憶體分佈圖
2. 寫一個**實體記憶體管理器（PMM）**，以 4 KB 頁框為單位分配/回收
3. 寫一個**分頁對應函式** `paging_map_page()`，把任意虛擬位址對應到任意實體頁框

這是下一章執行使用者程式的前提：使用者程式需要自己的、受保護的記憶體。

## 功能

- 第 8 章的全部功能
- **新增**：loader 用 `int 0x15, EAX=0xE820` 偵測記憶體，結果存在 `0x5000`
- **新增**：位元圖（bitmap）實體頁框配置器：`pmm_alloc_page()` / `pmm_free_page()`
- **新增**：4 層分頁表走訪與建立：`paging_map_page(virt, phys, flags)`
- **新增**：分頁錯誤示範（存取未對應的位址）

## 與第 8 章的差異

| 檔案 | 變化 |
|------|------|
| `boot/loader.asm` | 新增 `detect_memory`（E820） |
| `kernel/pmm.c` / `pmm.h` | 新增：實體記憶體管理 |
| `kernel/paging.c` / `paging.h` | 新增：分頁對應 |
| `kernel/x86.h` | 新增 `read_cr3()`、`invlpg()` |
| `kernel/main.c` | 顯示記憶體分佈並測試配置與對應 |

## 原理說明

### E820 記憶體分佈圖

實體位址空間中不是每個地方都有 RAM：有的是 BIOS、有的是顯示記憶體、有的是 PCI 裝置。只有 BIOS 知道這些資訊，所以 loader 要在還能用 BIOS 的真實模式下先問好。

每次呼叫 `int 0x15`（`EAX=0xE820`、`EDX='SMAP'`）會得到一個 24-byte 的表項（起點、長度、類型），用 `EBX` 接續呼叫直到它變成 0。類型 1 代表可用的 RAM。

QEMU（128 MB）回報的分佈大致如下：

```
0000000000000000 - 000000000009fc00  usable        ← 640 KB 傳統記憶體
000000000009fc00 - 00000000000a0000  reserved      ← EBDA（BIOS 擴充資料區）
00000000000f0000 - 0000000000100000  reserved      ← BIOS ROM
0000000000100000 - 0000000007fe0000  usable        ← 1 MB 以上的主記憶體
...
```

### 位元圖配置器

把記憶體切成 4 KB 的頁框，每個頁框用 1 個 bit 記錄：1 = 已使用，0 = 空閒。

```
bitmap:  1 1 1 ... 1 | 0 0 0 0 1 0 0 ...
         └ 1 MB 以下 ┘  └ 1 MB 以上，可配置 ┘
```

為了簡單，本章只管理 **1 MB ~ 1 GB**：1 MB 以下放了核心、分頁表、BIOS 資料等，全部視為已用；1 GB 以上不在 loader 的恆等映射範圍內，核心沒辦法直接存取。

配置就是從頭找第一個 0 的 bit（first fit），改成 1；回收就是把 bit 改回 0。

### 分頁對應

第 4 章介紹過 4 層分頁表。`paging_map_page(virt, phys, flags)` 做的事：

```
1. 從虛擬位址切出 4 個索引（各 9 bits）
2. 從 CR3 取得 PML4
3. PML4[i] 不存在 → 向 PMM 要一頁當新的 PDPT，填入表項
4. PDPT[j] 不存在 → 建立新的 PD
5. PD[k]   不存在 → 建立新的 PT
6. PT[l] = phys | flags | PRESENT
7. invlpg：清除 TLB（CPU 的翻譯快取）中的舊資料
```

因為分頁表本身也在 1 GB 以內（恆等映射），實體位址可以直接當指標存取，這讓程式簡單很多。

> 限制：不能對應 0 ~ 1 GB 的虛擬位址，那裡是 2 MB 大分頁，沒有 PT 這一層。本專案的使用者空間從 1 GB（`0x40000000`）開始，正好避開。

### 分頁錯誤（Page Fault）

存取沒有對應的虛擬位址，CPU 產生例外 14。**CR2** 存放出錯的位址，**錯誤碼**說明原因：

| bit | 意義（1 時） |
|-----|-------------|
| 0 | 頁面存在（是權限問題，不是沒對應） |
| 1 | 寫入造成的 |
| 2 | 在使用者模式（ring 3）發生 |

## 程式碼導讀

- `loader.asm` 的 `detect_memory`：E820 迴圈，結果存在 `0x5000`（數量）與 `0x5008`（表項陣列）。
- `pmm.c`：`pmm_init()` 走訪 E820 表，把可用頁框標為空閒；`pmm_alloc_page()` 會先把頁框清零。
- `paging.c`：`get_next_table()` 取得或建立下一層表格；`paging_map_page()` 走完 4 層。
- `main.c`：測試配置 → 回收 → 再配置（得到同一頁）→ 對應到 `0x40000000` → 透過虛擬位址寫、透過實體位址讀 → 按任意鍵觸發分頁錯誤。

## 建置與執行

```sh
make run
```

### 預期畫面

```
[pmm] BIOS E820 memory map (7 entries):
  0000000000000000 - 000000000009fc00  usable
  ...
[pmm] 32480 free pages (126 MB)

[test] alloc a = 100000, b = 101000
[test] free a, then alloc c = 100000 (reused a)
[test] mapped virt 40000000 -> phys 101000
[test] read via physical address: "written via virtual address"
[test] press any key to access unmapped address 0x50000000...

!!! CPU EXCEPTION 14: Page Fault !!!
  ...
  CR2=50000000 (faulting address)
```

## 動手試試

1. 用 `qemu-system-x86_64 -m 512M ...` 開機，看看 E820 與可用頁數的變化。
2. 把同一個實體頁框同時對應到兩個虛擬位址，寫其中一個、讀另一個。
3. 加一個 `paging_unmap_page(virt)`：清除 PT 表項並 `invlpg`，再存取看看。
