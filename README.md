# 单词记忆器（STC89C52RC + HS12864-15C）

基于 8051 的便携单词记忆器：4 行中文界面、4 按键、错题本、掉电保存、串口导入词库。
全部代码用 SDCC 编译，固件 8069 B / 8192 B。

- 特性：4 行中文（GB2312）界面 / 4 按键 / 错题本 / 掉电保存错题与当前词库 /
  串口导入（可回滚）/ 8192B Flash 内实现
- 开发/验收计划：[PLAN.md](PLAN.md)
- UI 与驱动的硬性要求：[SPEC.12864.md](SPEC.12864.md)
- 旧 LCD1602 版本存档：[PLAN.1602.md](PLAN.1602.md)

---

## 1. 硬件框图

```
                  +--------------------------------------------+
   11.0592 MHz -->| XTAL1 / XTAL2                             |
                  |                                            |
   KEY1 (上) ---->| P1.3                                       |
   KEY2 --------->| P1.2          STC89C52RC                   |
   KEY3 (OK) ---->| P1.1     (AT89C52 兼容，见 §8)              |
   KEY4 (下) ---->| P1.0                                       |
                  |                                            |
                  | P3.2 (CS)  ----+                          |
                  | P3.3 (SID) ----+                          |
                  | P3.4 (SCLK) ---+----> HS12864-15C          |
                  | P3.5 (RST#) ---+      ST7920 / 128x64 点阵   |
                  |                        内置 GB2312 字库      |
                  |                                            |
                  | P3.0 RXD <---------- USB-TTL TX             |
                  | P3.1 TXD ----------> USB-TTL RX             |
                  |                                            |
                  | 片内 4KB EEPROM  0x2000-0x2FFF             |
                  +--------------------------------------------+
```

模块侧接线（HS12864-15C，串行模式）：

| 模块脚 | 名称 | 接到 |
| :-- | :--- | :--- |
| 1 / 2 | VSS / VDD | GND / VCC(5V) |
| 3 | V0 | 对比度（必须调，悬空多半没字） |
| **5** | **RS(CS)** | **P3.2**（高有效，每个字节脉冲一次） |
| **6** | **R/W(SID)** | **P3.3** |
| **7** | **E(SCLK)** | **P3.4** |
| 8–14 | DB0–DB7 | 悬空（串行模式） |
| **15** | **PSB** | **必须真的接 GND**（悬空＝并口模式，屏只显示底色） |
| 16 / 18 | NC | 悬空 |
| **17** | **RST#** | **P3.5**（低有效，初始化时低脉冲 2 ms） |
| 19 / 20 | LEDA / LEDK | VCC / 100Ω → GND |

按键：四个开关另一端全部接 GND，靠 P1 内部弱上拉，低有效。

| 丝印 | MCU | 功能 |
| :-- | :-- | :-- |
| KEY1（上） | P1.3 | UP / 上一个 |
| KEY2 | P1.2 | DOWN / 下一个 |
| KEY3 | P1.1 | OK = V（掌握 / 消灭）、翻面 |
| KEY4（下） | P1.0 | Cancel = X（记错 / 保留）、返回（长按回主菜单） |

---

## 2. 软件框图

```
 应用层     main.c
            4 态 FSM / 行缓冲 / 1s 提示 / 按键分发 / 150ms 防误触
            |
 显示链路   display.c  ---->  lcd12864.c  ---->  HS12864-15C
            4x16 行缓存       三线 24bit 帧       ST7920
            只刷变化行        CS 每字节脉冲       行地址 0x80/0x90/0x88/0x98
            全角补空格        复位/上电时序
            |
 输入链路   key.c  ---->  timer.c
            4 键消抖 20ms    Timer0 10ms tick（长按 800ms）
            短按/长按        Timer1 精确 delay（LCD 时序用）
            |
 业务层     vocab.c  ---->  error_log.c  ---->  eeprom_record.c  ---->  iap_eeprom.c
            双 Bank          12B 状态记录       reserve+payload+commit   片内 4KB
            按位置评分       位图 + bank + count  （掉电半条记录被跳过）    EEPROM
            错词本/删除      双扇区滚动
            |
 导入链路   serial_vocab.c  ---->  uart.c
            A5 帧 + 顺序校验      Timer2 9600 8N1
            停等 ACK / NAK         RX 环形缓冲（中断）+ TX 轮询
```

横切模块：`timing.h`（所有等待时间分层）、`memspace.h`（缓冲放 XRAM 还是 idata）。

| 模块 | 职责 | 刻意不做 |
| :--- | :--- | :--- |
| `display.c` | 行缓存、差异刷新、按列补空格（全角必须偶地址） | 不做排版/分页 |
| `lcd12864.c` | 24 位串行帧、CS 每字节脉冲、行地址表、上电时序 | 不认识中文 |
| `vocab.c` | 双 Bank、按位置评分、错词本 | 不碰引脚 |
| `error_log.c` | 状态记录：错题位图 + 当前 bank + 词数 | 不存词库 |
| `serial_vocab.c` | 帧解析、顺序校验、ACK/NAK | 不做 CSV/编码 |

## 3. 界面状态机（4 态）

```
                     MENU
        >1.每日背词   2.重点错词(nn)   3.热词库导入   4.清空错词本
          |                |                |              |
      OK  |            OK  |            OK  |          OK  |
          v                v                v              v
      +--------+      +--------+      +--------+   清空错题本
      |  WORD  |      |  WORD  |      | IMPORT |   + 1.5s 提示
      |  每日  |      | 错词本 |      | 等待/  |   （留在 MENU）
      +---+----+      +---+----+      | 接收   |
          |                |           +---+----+
          |                |               |
          | OK=V 掌握      | OK=V 消灭     | Cancel 中止
          | Cancel=X 记错  | Cancel=X 保留 |
          |                |               v
          |                |             MENU
          +--------+-------+
                   |  全部评完
                   v
              +----------+
              | SUMMARY  |  已答 / 掌握 / 正确率
              +----+-----+
                   | OK -> 重测本轮（回到 WORD）
                   | Cancel -> MENU

  WORD 未翻面：Cancel（短/长）直接回 MENU
  WORD 翻面后：上下键忽略；Cancel 长按回 MENU
```

屏面排布（16 字节/行）：

```
 [001/010] 普通        [001/010] v.          [ 错词01/01]
 abandon               abandon               accurate
 v.                    放弃, 遗弃           准确的, 精确
 [按OK看释义]          OK掌握 CAN记错        OK消灭 CAN保留
     未翻面                 翻面后               错词本
```

按键语义（与 §1 表一致）：

| 场景 | OK（P1.1 / KEY3） | Cancel（P1.0 / KEY4） |
| :--- | :--- | :--- |
| 菜单 | 进入 | — |
| 未翻面 | 翻面看释义 | 回主菜单（长按亦可） |
| 背词翻面后 | **V 掌握** | **X 记错** |
| 错词本翻面后 | **V 消灭** | **X 保留** |
| 结算页 | 重测本轮 | 回主菜单 |

评判后提示 1.0 s（信息类 1.5 s），只改写第 3 行；判定后 150 ms 内忽略重复按键，
之后任意键立即收起提示并执行。

---

## 4. EEPROM 布局（4 KB = 8 扇区）

```
        +----------------------------------+
 0x2000 | 状态日志 A   512B                |  12B/槽 × 42 槽
        +----------------------------------+
 0x2200 | 状态日志 B   512B                |  双扇区滚动，取 seq 最新
        +----------------------------------+
 0x2400 | 词库 Bank0   1536B               |  36B/槽，14 槽/扇区 = 42 物理槽
 0x2600 |                                  |
 0x2800 |                                  |
        +----------------------------------+
 0x2A00 | 词库 Bank1   1536B               |  导入时写这里，END 才切换
        |                                  |
 0x2E00 |                                  |
        +----------------------------------+
 0x3000   （4KB 结束）
```

容量：内置 10 词 + 动态 38 词 = 48（= 错题位图容量）。
释义上限 12 字节（6 个汉字），一屏一行，不分页。

---

## 5. 串口导入

```
 PC: tools/vocab_import.py                        设备: serial_vocab.c
 -------------------------                        ----------------------
 A5 02 02 0A 00            --------------->     擦除非活动 Bank (3 扇区)
                           <---------------     06 (ACK)
 A5 03 24 00 00 <34B词>    --------------->     写一条 36B 记录
                           <---------------     06
 A5 03 24 01 00 <34B词>    --------------->     ...
 A5 03 24 ...              ...
 A5 04 00                  --------------->     追加状态记录 bank+count
                           <---------------     06 (提交完成)
```

- `RECORD` 的 index 必须等于已收条数（顺序错 → NAK `T`）；`END` 必须收满 → 否则 NAK `T`。
- 应答：`06` ACK；`15` + 原因码（`F` 格式 / `N` 空间 / `S` 保存失败 / `T` 序号 / `A` 未开始）。
- 全程写非活动 Bank，`END` 才提交：**ABORT / 超时 / 掉电都不会破坏旧词库**。
- 设备只在与 PC 通信的「3.热词库导入」界面轮询 UART：
  **先让屏上出现“等待连接”，再运行工具**（工具对 BEGIN 最多尝试 4 次）。

```bash
# 设备：菜单 -> 3.热词库导入
python3 tools/vocab_import.py --port /dev/ttyUSB0 data/vocab.csv   # Windows: COM3

# 离线检查帧 / 用固件同一份解析器回放
python3 tools/vocab_import.py --dry-run /tmp/frames.bin
make framecheck
```

---

## 6. 构建与烧写

```bash
make                 # build/main.hex      真机（STC89C52RC，IAP+UART+XRAM）
make sim             # build/sim/main.hex  仅 UI 逻辑，帧缓存 stub，供 s51 脚本
make simlcd          # build/simlcd/main.hex 真 SPI + 无 XRAM + 真提示时长（AT89C52/Proteus）

make lcdtest         # 点屏 + P1=0xNN 按键读数（950B）
make uarttest        # 9600 串口诊断 + 8 种接口组合扫描（1754B）
make pantest         # ASCII + GB2312 黑方块/清屏交替（893B）

make vocab           # data/vocab.csv  -> inc/vocab_builtin.h（纯 ASCII \xNN）
make ui              # data/ui_text.utf8.h -> inc/ui_text.h（GB2312）
make check-generated # 生成物是否与数据源一致
make check-encoding  # 源码编码守卫（非 UTF-8 必须是合法 GB2312）
make hosttest        # 主机上跑导入协议 + 双 Bank 提交
make framecheck      # 用主机回放 vocab_import.py 生成的帧（FRAMES=... 指定文件）

python3 tools/check_sim_ui.py   # s51 端到端校验 18 屏
```

烧写用 STC-ISP 或 `stcflash.py`/`stcgal`（需冷启动）：

```bash
python3 tools/stcflash.py -p /dev/ttyUSB0 build/main.hex
```

换 16K/32K 的 RD+ 芯片：`make CODE_SIZE=16384 EEPROM_BASE=0x4000`（EEPROM 基址随程序空间末尾移动）。

工具链：SDCC 4.x、GNU make、Python 3（重新生成头文件/运行工具时需要）、
pyserial（串口导入用）。

---

## 7. 目录

```
inc/     common.h(引脚/键位)  timing.h(所有等待)  memspace.h(XRAM/idata)
         lcd12864.h display.h key.h vocab.h error_log.h serial_vocab.h
         timer.h uart.h reg52.h
         ui_text.h(GB2312生成物) vocab_builtin.h(ASCII生成物)
src/     main.c(FSM) lcd12864.c display.c key.c vocab.c error_log.c
         serial_vocab.c eeprom_record.c iap_eeprom.c uart.c timer.c
data/    vocab.csv(UTF-8 词表)  ui_text.utf8.h(UTF-8 文案)
tools/   vocab_gen.py ui_gen.py vocab_import.py check_encoding.py
         check_sim_ui.py host_protocol_test.c host_frames.c host_stubs.c
         lcdtest_main.c uarttest_main.c pantest_main.c stcflash.py
```

---

## 8. 资源与限制

| 目标 | ROM | XRAM | 说明 |
| :--- | ---: | ---: | :--- |
| `make` | 8069 / 8192 | 193 / 256 | 余 123 B，加功能前先瘦身 |
| `make sim` | 5102 / 8192 | 153 / 256 | 快提示档，供脚本 |
| `make simlcd` | 4885 / 8192 | **0** | AT89C52 无 MOVX RAM |
| `make lcdtest` | 950 | 0 | |
| `make uarttest` | 1754 | 0 | |
| `make pantest` | 893 | 0 | |

硬限制：

- **AT89C52 没有片内 EEPROM，也没有 MOVX 内存**：只能跑 `simlcd`（无掉电保存/导入），
  或换 STC89C52RC。STC 的 4 KB EEPROM 在 `0x2000–0x2FFF`。
- ST7920 文本模式行地址是 `0x80 / 0x90 / 0x88 / 0x98`（不是 `0xA0/0xB0`）。
- **全角字符必须落在偶 DDRAM 地址**，`display_row_bytes()` 会自动补一个空格。
- 串口导入时设备必须停在「3.热词库导入」界面。

排障顺序（真机点不亮时）：

1. **PSB 是否真的接 GND**（万用表量模块脚 15 对地）——悬空会被判成并口，只显示底色；
2. V0 对比度是否调过；
3. `/RST`（脚 17）是否被拉高、`PSB`/`V0` 是否焊好；
4. 烧的是不是 `build/main.hex`（`build/sim/main.hex` 不驱动引脚）；
5. `make lcdtest` 看 `P1=0xNN` 验证按键、`make pantest` 看黑块/空白是否交替。
