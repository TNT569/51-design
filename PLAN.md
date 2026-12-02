# 基于 STC89C52RC + ST7920 12864 的单词记忆器开发计划

> 硬件：STC89C52RC（8KB Flash / 512B RAM / 4KB 片内 EEPROM，8 扇区 ×512B，
> `0x2000–0x2FFF`）、11.0592 MHz 12T、ST7920 12864（内置 GB2312 字库，三线串行）、4 按键。
>
> 旧 1602 交付说明：[PLAN.1602.md](PLAN.1602.md)；交互硬约束：[SPEC.12864.md](SPEC.12864.md)。
> 精简版取舍见第 9 节“与 SPEC 的差异”。

## 1. 目标

- 4 行 × 16 DDRAM 字节中文界面：主菜单 / 背词（含翻面）/ 串口导入 / 结算。
- GB2312：半角 1 字节、汉字 2 字节，行宽严格 ≤16 字节，不足补空格。
- 只在初始化清屏一次；只重写变化行，无可见闪烁。
- 掉电保存错题位图与“当前词库”（bank + count）；导入失败不破坏旧词库。

## 2. 硬件与引脚

| 外设 | 引脚 | 说明 |
| :--- | :--- | :--- |
| HS12864-15C RS(CS) | `P3.2` | 模块脚 5；三线串行，**每字节 CS 高→低（说明书 WCOM 的 CLR CS）**，行地址 `0x80/0x90/0x88/0x98` |
| HS12864-15C R/W(SID) | `P3.3` | 模块脚 6（串行数据） |
| HS12864-15C E(SCLK) | `P3.4` | 模块脚 7（串行时钟） |
| HS12864-15C RST# | `P3.5` | 模块脚 17；初始化时低脉冲 2ms 再拉高，随后等 40ms |
| 12864 PSB / LED | GND / VCC–100Ω–GND | **PSB 必须真的接到 GND**：悬空时 ST7920 把高阻判为高电平，会进并口模式，屏上只剩底色点阵；背光常亮 |
| 按键 KEY4..KEY1（下→上） | `P1.0` / `P1.1` / `P1.2` / `P1.3` | 开关下拉到 GND，内部弱上拉；默认映射 KEY1=UP、KEY2=DOWN、KEY3=OK、KEY4=Cancel |
| UART RXD / TXD | `P3.0` / `P3.1` | 9600 8N1，Timer2（`RCAP2=0xFFDC`） |

## 3. EEPROM 布局（4KB = 8 扇区）

| 地址（基址 + 偏移） | 用途 | 记录 |
| :--- | :--- | :--- |
| `+0x000–0x3FF` | 状态日志（错题位图 + bank + count），2 扇区滚动 | 12B/槽，42 槽/扇区 |
| `+0x400–0x9FF` | 词库 Bank0（3 扇区） | 36B/槽，14 槽/扇区 = 42 物理槽（可用 38） |
| `+0xA00–0xFFF` | 词库 Bank1（3 扇区） | 同上，导入时写、`END` 后切换 |

- 基址：89C52RC(8K)=`0x2000`；换 16K/32K 芯片时 `make EEPROM_BASE=0x4000/0x8000`。
- 记录格式：`reserve(1) + payload + commit(1)`。commit 最后写，掉电半条记录会被跳过；
  **不做 CRC**（省一整套校验代码）。
- `Word` = `spelling[17] + part[4] + meaning[13]` = **34B**，加 2B 开销 = 36B/槽。
- 释义 **≤12 字节（6 汉字）**，一屏一行，不分页；为放 10 条内置词而定，见 §14。
- 状态记录：`seq(2) + 错题位图(6) + bank(1) + count(1)`。
  槽位有效性 = `slot < count`，**没有库头结构、没有 valid 位图**。
- 容量：内置 10 词 + 动态 38 词 = **48**（= 错题位图容量；物理 42 槽，受位图限制只用 38）。
- 导入提交 = 追加一条指向新 bank/count 的状态记录；旧 bank 直到下次导入才擦除。

## 4. 软件结构

```text
inc/common.h          引脚/键位/显示几何
inc/lcd12864.h        ST7920 三线底层（cmd/data/set_line/write_row）
inc/display.h         4x16 行缓存 + 差异刷新（只补空格，不做宽度计算）
inc/key.h             4 键短按/长按事件
inc/vocab.h           词库、双 Bank、按位置评分、错词本、导入
inc/error_log.h       错题位图 + 库选择（同一条 12B 状态记录）
inc/serial_vocab.h    A5 帧导入协议
inc/timer.h           Timer0 10ms 时基 + tick 计数 + 精确 delay
inc/ui_text.h         [生成物] GB2312 文案，源 data/ui_text.utf8.h
inc/vocab_builtin.h   [生成物] 内置 8 词，源 data/vocab.csv
src/*.c               实现；main.c 为 4 态状态机
tools/vocab_gen.py    CSV(UTF-8) -> 纯 ASCII (\xNN) 头文件
tools/ui_gen.py       UTF-8 文案 -> GB2312 头文件
tools/vocab_import.py 串口烧库（A5 帧 + 停等 ACK）
tools/check_encoding.py / check_sim_ui.py / host_protocol_test.c / host_stubs.c
```

## 5. 资源实测（最终）

| 构建 | ROM | 余量 | XRAM | 内部 RAM 栈 |
| :--- | ---: | ---: | ---: | :--- |
| 旧 1602 版 | 6288 / 8192 | +1904 | 106/256 | 89B |
| 上一版（重设计） | 11295 / 8192 | **−3103** | 254/256 | 99B |
| **本版（精简 + 点屏对齐 + 偶地址/行地址修正 + 提示时长）** | **8009 / 8192** | **+183** | 197/256 | 131B |
| `make sim`（帧缓存 stub，无 EEPROM/UART） | 5046 / 8192 | +3146 | 153/256 | 110B |
| `make simlcd`（真 SPI + 无 XRAM，AT89C52/Proteus） | 4831 / 8192 | +3361 | **0** | 88B |
| `make lcdtest`（仅点屏冒烟） | 828 / 8192 | — | 4/256 | — |

真机版分模块：main 1969、vocab 1638、error_log 835、serial_vocab 601、lcd12864 328、
iap 290、uart 261、eeprom_record 254、display 252、key 230、timer 180，
加 CONST 与 SDCC 库（`__divuint`/`__gptr*`/`memset`）约 990。

精简带来的主要削减：去掉分页与分行宽度计算（−278）、去 settings/续测（−580）、
去 CRC 与库头（−700）、状态 6→4 与合并 A/B 屏（−900）、内置词 12→8（−152）、
`memcmp`/`moduint`/`memcpy` 库调用（−240）。

若换 16K/32K 芯片，`make CODE_SIZE=16384 EEPROM_BASE=0x4000` 可直接构建（余量更大）。

## 6. 构建配置（三套镜像）

| 目标 | 产物 | 显示 | 存储/串口 | XRAM | 用途 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `make` | `build/main.hex` | 真 SPI | IAP EEPROM + UART | 197B（STC AUXRAM） | STC89C52RC 真机 |
| `make simlcd` | `build/simlcd/main.hex` | **真 SPI** | 编译掉 | **0**（全放 idata） | Proteus/AT89C52 + ST7920 模型 |
| `make sim` | `build/sim/main.hex` | idata 帧缓存（不驱动引脚） | 编译掉 | 0 | `s51` 脚本 dump 校验（提示时长用 30/100ms 的测试档） |
| `make lcdtest` | `build/lcdtest.hex` | 真 SPI | 无 | 仅 4B 自检 | 点屏冒烟 |

提示时长由 `WORD_TESTER_FAST_TIMING` 控制：只有 `make sim`（脚本校验）用 3/10 tick 的短档，
`make` 和 `make simlcd` 都用真实的 1.0s/1.5s，所以 Proteus 里也能正常读提示。

**为什么必须区分 `__xdata`**：

| 芯片 | 片内 RAM | MOVX（`__xdata`） |
| :--- | :--- | :--- |
| AT89C52 | 256B = 128B 直接 + 128B 间接 | 走外部总线；无外扩时读回 `0xFF` |
| STC89C52RC | 512B = 上面 256B + 256B AUXRAM | 可用（`AUXR.EXTRAM=0`） |

AT89C52 上把行缓冲放 `__xdata` 会读出 `0xFF`，整行写 `0xFF` → 屏上“完全干净”。
因此 `WORD_TESTER_NO_XRAM` 把 `BUFFER_SPACE` 切到 `__idata`，并编译掉 4×16 行 shadow
（改回整行刷新）；`build/simlcd/main.hex` 实测 4745B ROM、XRAM 0、栈 90B。

```bash
make                                  # 真机固件（8192/0x2000）
make simlcd                           # AT89C52/Proteus：真点屏、无 XRAM、无 EEPROM/UART
make CODE_SIZE=16384 EEPROM_BASE=0x4000   # 换 RD+ 芯片时
make sim                              # s51 UI 校验镜像（帧缓存 stub）
make lcdtest                          # 最小点屏固件（826B）
make vocab / make ui                  # 重新生成词库/文案头文件（生成物已入库）
make check-encoding / check-generated # 编码与生成物一致性
make hosttest                         # PC 上跑导入协议 + 双 Bank 提交
python3 tools/check_sim_ui.py          # s51 端到端 UI 校验
```

## 7. 交互（4 态 + 行 3 提示）

```
MENU     上下选 4 项，OK 进入，Cancel 无效（无电池、无休眠）
WORD     revealed=0：词 + 词性 + [按OK看释义]；上下切词；Cancel（短/长）回菜单
         revealed=1：词 + 释义 + “OK掌握 CAN记错”／错词本“OK消灭 CAN保留”
                   OK     = V（掌握 / 消灭）
                   Cancel = X（记错 / 保留）
         上下在 revealed 时忽略；Cancel 长按回菜单
         评判后提示停 1.0 秒（只改写第 3 行），判定后 150ms 内忽略重复按键，
         之后任意键立即结束提示
IMPORT   串口接收，Cancel 中止并回菜单
SUMMARY  已答/掌握/正确率 + “OK: 重测 X: 菜单”
```

按键映射（与丝印）：**KEY1=P1.3=UP / KEY2=P1.2=DOWN / KEY3=P1.1=OK / KEY4=P1.0=Cancel**。
X/V 的动作在 `main.c` 的 `SCREEN_WORD` 分支里：当前 OK 走 `judge(true)`/`error_judge(true)`
（V：掌握/消灭），Cancel 走 `judge(false)`/`error_judge(false)`（X：记错/保留）；
想互换只需交换这两个调用并同步 `UI_HINT_*` 文案。

**错词本判定后的状态复位**：`error_judge()` 两个分支都必须把 `revealed` 置 0。否则
判定完直接显示“已翻面”的下一个词，此时短按 Cancel 会变成“保留”，看起来像卡在错词本
回不到正常模式。

- 一轮评完自动进入 SUMMARY（硬性要求保留）。
- 提示时长：评判类（已掌握/已记错/已移除/已保留）**1.0 s**；信息类
  （已清空/词库为空/保存失败/已中止）**1.5 s**。判定后 150ms 输入锁防误触，
  锁外任意键立刻收起提示并执行该键（不再“等提示时按键被吞”）。
- 菜单第 4 项“清空/设置”当前为一键清空错词本。
- 错词本 OK 移除当前词（索引不变、末尾回绕、空表回菜单），Cancel 短按保留，
  Cancel 长按回菜单且不记错。

## 8. 串口导入协议

```text
A5 | TYPE | LEN | PAYLOAD
02 BEGIN  len 2  = count（1..38，超过 NAK 'N'，不擦任何扇区）
03 RECORD len 36 = index(2) + Word(34)，index 必须等于已收条数（否则 NAK 'T'）
04 END    len 0  = 提交（必须已收满 total，否则 NAK 'T'）
05 ABORT  len 0
应答：06 ACK；15 + 原因码（F 格式 / N 空间 / S 保存失败 / T 序号 / A 未开始）
```

- 无 CRC：帧短、PC 工具是唯一写入方，靠停等 ACK 与长度检查兜底。
- 全程写非活动 Bank；`END` 追加状态记录（bank+count）为唯一提交点，ABORT/超时/掉电都不动旧库。
- IAP 擦扇区在临界区阻塞数十毫秒，主机必须收到 ACK 再发下一帧。
- **设备只在与 PC 通信的“3.热词库导入”界面轮询 UART**，所以顺序是：
  设备上电 → 菜单选 3 → 屏上出现“等待连接” → 再运行工具。工具对 BEGIN 默认重试 4 次
  （`--retries`），期间在设备上进入该界面即可，不必抢时间。
- 用法：`python3 tools/vocab_import.py --port COM3 data/vocab.csv`
  （`--dry-run` 只生成帧不发送；`--timeout` / `--retries` 可调）。
- **离线协议自检**：`make framecheck` 会用 `--dry-run` 生成 `/tmp/frames.bin`，再逐字节喂给
  **固件里同一份解析器**（主机编译），打印每帧 ACK/NAK 与导入后的词表。改协议或改工具后
  先跑这个，不用上板。实测 10 词 = 398 字节 / 12 帧 → 12×ACK，`quiz_total=20`。

## 9. 与 SPEC 的差异（本次精简确认）

| SPEC 要求 | 本版实现 | 原因 |
| :--- | :--- | :--- |
| 长释义按每页 8 汉字分页 | 释义 ≤16 字节（8 汉字），不分页 | 省分页/宽度代码，Flash 不足 |
| 当前索引/设置持久化 | 只持久化错题位图 + bank/count | 省 settings 模块与写入 |
| 热词导入 CRC + 失败回滚 | 无 CRC；保留“提交点”回滚语义 | 协议代码 959→601 |
| 错词本独立页面 | 与 WORD 屏合并（标志位区分） | 状态 6→4 |
| 行宽按显示宽度截断 | 只补空格到 16 字节，来源全部受工具/协议长度约束 | 砍掉分词与宽度累加 |

## 10. 测试状态

已通过：

- `make`：7832/8192，XRAM 197/256，栈 131B；`make sim`：4846/8192。
- `python3 tools/check_sim_ui.py`：**16 屏**端到端（菜单、翻面、上下切词、掌握/记错、
  错词本计数/移除/清空、SUMMARY 与 100% 正确率）。
- `make hosttest`：BEGIN/RECORD/END 全通、错 LEN NAK、乱序 index NAK、超容量 NAK、
  ABORT 后旧词库完好、记录不全 END 被拒。
- `make check-encoding`、`make check-generated`。

待真机：

- 4 行中文显示、每行 16 字节、刷新无残影、汉字不跨字节错位。
- 20ms 消抖 / 800ms 长按 / 300ms 提示时序。
- EEPROM 掉电：状态日志扇区回收、导入提交瞬间断电、导入中断电。
- 9600 实际烧库、拔线、超时、超容量。

## 11. 点屏诊断（真机不亮的排查）

**已经排除**：把两个驱动的 24 位帧逐位模拟比对，`0x30/0x0C/0x01/0x06/0x80/数据`
全部逐位相同，位序、5 个同步位、RW/RS、半字节拆分都一致。所以不是帧格式问题。

与 `12864demo` 的行为差异（按可疑程度排序）：

| # | demo（真机已验证可点亮） | 本版原来 | 处理 |
| :-- | :--- | :--- | :--- |
| 1 | `CS` 上电拉高后**从不变化** | 每发送 1 字节 `CS` 高→低脉冲一次 | **改为常高**，与 demo 一致；需要 CS 边沿的模块可 `-DLCD_CS_PULSE_PER_BYTE=1` |
| 2 | 上电后 P2=0xFF（CS/SID/SCLK 全高），首个 bit 是 1→0→1 | 初始化前把 CS、SCLK 拉低 | 改为 `CS=SID=SCLK=1`，与 demo 的空闲电平一致 |
| 3 | `0x01` 后延时 10ms | 2ms | 改为 10ms |
| 4 | 点屏前不做任何别的事 | 先扫 4KB EEPROM（84 槽），**扫完才第一次绘制** | 新增**启动横幅**：`lcd_init()` 后立刻写第 1 行 `ST7920 12864 OK`，再扫 EEPROM |
| 5 | 只有一个 hex | `make` 出 `build/main.hex`，`make sim` 出 `build/sim/main.hex`（**不含真实点屏代码**） | 烧写提示已在 `make` 输出里打印；冒烟固件单列 |

**三步定位**：

1. `make lcdtest` → 烧 `build/lcdtest.hex`（796B，只有驱动，无按键/EEPROM/UART）。
   显示 4 行（含“中文测试 OK”）→ 接线、PSB、对比度、驱动都没问题。
   仍然全黑 → 先查 `PSB` 是否低、`RST` 是否高、V0 对比度；再试
   `make lcdtest CPPFLAGS=-DLCD_CS_PULSE_PER_BYTE=1` 验证 CS 边沿型模块。
2. `make` → 烧 **`build/main.hex`**（不是 `build/sim/main.hex`）。
   应立刻看到横幅 `ST7920 12864 OK`，随后被主菜单覆盖。
   - 有横幅、没菜单 → 卡在 EEPROM 扫描/词库初始化，与点屏无关；
   - 连横幅都没有 → 镜像不对或硬件问题，回到第 1 步。
3. 需要看寄存器/时序时，用 `make lcdtest` 的镜像配合逻辑分析仪量 `P3.2/3.3/3.4`，
   预期每字节约 24 个 SCLK（约 40kHz）+ 72µs 间隔。

## 12. 全角字符必须落在偶 DDRAM 地址（真机/Proteus 已复现）

第一版菜单在 Proteus 上显示成：

```
>1. 咳毡炒
 2. 氏愦泶 00)
```

不是编码问题（`inc/ui_text.h` 是合法 GB2312，逐字节仿真 dump 也正确）。原因是 ST7920 的
全角解码规则：**首字节必须落在偶 DDRAM 地址**，落奇地址时该字节显示为空白，其后的字节
重新两两配对：

```
>1.每日背词  = 3E 31 2E | C3 BF | C8 D5 | B1 B3 | B4 CA
                 ASCII   ↑奇地址，C3 被吞
显示为        = 3E 31 2E 20 | BF C8(咳) | D5 B1(毡) | B3 B4(炒) | CA(空)
```

demo 的中文从 `0x90`（偶）开始所以正常。修复放在**行构造的出口** `display_row_bytes()`：
遇到 `>=0x81` 的首字节而当前列为奇数时，先补一个空格（并保证补完仍不超 16 字节）。
因此菜单变成 `>1. 每日背词`、`[001/008] 普通`、`[ 错词01/01]`、`X 记错 V掌握` 等，
多出的空格是硬件约束，不是排版失误。`4.清空/设置` 因为 `/` 会把“设置”挤到奇地址，
改成全中文 `4.清空错词本`。

**附带修掉的隐患**：`inc/vocab_builtin.h` 曾被发现是“原始 GB2312 字节且丢字节”的版本
（`benefit`→`benefet`、释义只剩 4 字节），导致释义行只显示“放弃”。生成器本身正确，
是文件被覆盖后 mtime 变新、`make` 不再重生成。现在 `make check-encoding` 增加守卫：
`inc/vocab_builtin.h` 必须是纯 ASCII（只允许 `\xNN` 转义），否则直接失败。

Proteus 上的验证顺序：`make simlcd` → 烧 `build/simlcd/main.hex`（真 SPI、XRAM 0），
应显示 `>1. 每日背词` / ` 2. 重点错词(00)` / ` 3. 热词库导入` / ` 4. 清空错词本`。

## 13. 文本模式行地址（第 3/4 行不显示的原因）

ST7920 文本 DDRAM 的 4 行起始地址是：

| 行 | 地址 | 说明 |
| :-- | :--- | :--- |
| 1 | `0x80` | 0x80–0x8F |
| 2 | `0x90` | 0x90–0x9F |
| 3 | **`0x88`** | 0x88–0x97 |
| 4 | **`0x98`** | 0x98–0xA7 |

`0xA0/0xB0` 是图形 RAM 的行，不是文本第 3/4 行（demo 只画前两行，所以从没暴露这个问题）。
`src/lcd12864.c` 现在用一张 `__code` 表 `{0x80,0x90,0x88,0x98}`，每行写满 16 字节。

**回归守卫**：仿真 stub 的 `lcd_write_cmd()` 用**硬编码**的 0x80/0x90/0x88/0x98 解码行选择，
故意不引用驱动自己的表。已做负向验证：把表改回 `0xA0/0xB0` 后
`python3 tools/check_sim_ui.py` 立刻在第 1 屏报第 3/4 行为空——与 Proteus 上的现象一致；
改回正确地址后 16 屏全过。

## 14. 内置词 8→10 与释义长度

为了让内置词从 8 条加到 10 条而**不增加 Flash**，把释义上限从 16 字节收到 12 字节：

| | 之前 | 现在 |
| :--- | :--- | :--- |
| `Word` | `17+4+17 = 38B` | `17+4+13 = 34B` |
| 槽 | 40B（12/扇区） | 36B（14/扇区） |
| Bank 物理槽 | 36 | 42 |
| 内置词表 | 8 × 38 = 304B | 10 × 34 = 340B（+36B） |
| 容量 | 8 + 36 = 44 | **10 + 38 = 48**（位图上限 48，故动态只用 38） |
| 释义 | ≤8 汉字 | ≤6 汉字（如 `放弃,遗弃`） |

容量上限仍由错题位图的 48 位决定，所以物理 42 槽里只用 38。若以后想要回 8 汉字释义，
把 `VOCAB_MEANING_LEN` 改回 16、槽改 40、`VOCAB_DATA_SLOTS` 改 36 即可，ROM 约 +40B。

## 15. 实际板级接线（已按 HS12864-15C + 四键板改码）

| 模块脚 | 名称 | 接到 |
| :-- | :--- | :--- |
| 1 / 2 | VSS / VDD | GND / VCC |
| 3 | V0 | 对比度 |
| **5** | **RS(CS)** | **P3.2** |
| **6** | **R/W(SID)** | **P3.3** |
| **7** | **E(SCLK)** | **P3.4** |
| 8–14 | DB0–DB7 | 悬空（串行模式） |
| 15 | PSB | GND |
| **17** | **RST#** | **P3.5**（初始化低脉冲 2ms） |
| 19 / 20 | LEDA / LEDK | VCC / 100Ω→GND |

按键（开关另一端全部接 GND，靠 P1 内部弱上拉，低有效）：

| 丝印 | MCU | 默认功能 |
| :-- | :-- | :-- |
| KEY1（上） | P1.3 | UP / 上一个 |
| KEY2 | P1.2 | DOWN / 下一个 |
| KEY3 | P1.1 | OK / 翻面、掌握、消灭 |
| KEY4（下） | P1.0 | Cancel / 记错、返回（长按回主菜单） |

键位只需改两处：`inc/common.h` 的 `KEY_BIT_*` 与 `src/key.c` 的两张事件表（表按 P1.0→P1.3 排列）。

**注意**：`P3.2/P3.3` 是 INT0/INT1、`P3.4/P3.5` 是 T0/T1。本工程未开外部中断，
Timer0/Timer1 都用内部时钟（`TMOD=0x11`，C/T=0），所以这四个引脚可以安全当 GPIO 用；
UART 仍占 `P3.0/P3.1`。

## 16. 串口联调固件（`make uarttest`）

点屏全黑时最难判断的是“MCU 有没有在跑”。这个镜像只用 UART + 点屏，无 EEPROM、无中断、
无 MOVX，AT89C52/STC 都能跑（1494B）：

```bash
make uarttest      # -> build/uarttest.hex
```

接线：USB-TTL 的 TX → `P3.0`(RXD)，RX → `P3.1`(TXD)，共地；终端 **9600 8N1**、无流控。
（波特率按 11.0592MHz 计算；若板上是 12MHz 会偏 8.5%，需要换 4800。）

上电串口会打印：

```text
HS12864-15C probe
P3 driven high, read 0xFF (expect bits 2-5 set)
P1 keys now 0x0F
variant A cs=0 nops=04 invert=0
...
```

- `P3 ... read 0xNN`：把 `P3.2–P3.5` 输出高后回读。**不是 0xFF** 说明某根线被拉低/短路
  （RST 分压、接线错、模块内部下拉）。
- `P1 keys now 0x0F` + 按键时打印 `P1=0x..`：串口直接当按键测试器用，不必看屏。
- 之后每约 2s 换一种接口组合（CS 空闲电平 / 每字节 CS 脉冲 / SCLK 速度 / 采样极性），
  共 8 种（A–H）。**哪个组合真的能点亮，屏上会自己写出 `PROBE <字母> cs... p...`**，
  串口也会打印同一行。把那个字母告我，就把该组合固化进 `src/lcd12864.c`。

8 种组合覆盖：

| 维度 | 取值 |
| :--- | :--- |
| CS | 0 常高 / 1 常高+每字节低脉冲 / 2 常低+每字节高脉冲 |
| SCLK 半周期 | 4 nop（约 5µs）/ 20 nop（约 25µs） |
| 采样极性 | 0 上升沿（ST7920 标称）/ 1 下降沿 |

## 17. 串口时序与上电流程（按 HS12864-15C 说明书 20150625）

说明书第 16 页给出的初始化流程（之前实现里有两处偏差，已按此修正）：

```
开电源 → 延时 >40ms → XRESET 低 → 高 → 延时 >100us
→ 30H → 延时 >100us → 30H → 延时 >37us
→ 0CH（显示开）→ 延时 >100us → 01H（清屏）→ 延时 >10ms → 06H
```

说明书第 7.4 节串口示例的关键点（之前没照做，Proteus 模型容忍了）：

| 要点 | 说明书 | 之前实现 | 现在 |
| :--- | :--- | :--- | :--- |
| CS | 每个字节 `SETB CS` … `CLR CS`，空闲低 | 常高（demo/Proteus 行为） | **每字节脉冲，空闲低** |
| 字节间等待 | `LCALL DEL_2MS`（2ms） | 72µs | 主驱动仍 72µs（指令时间）；探针/点屏测试用 2ms |
| 帧格式 | 5×1 + RW + RS + 0，再高半字节/低半字节各一字节，无关位补 0 | 一致 | 一致 |

`LCD_CS_PULSE_PER_BYTE` 默认改为 1；需要 CS 常高的模块可 `-DLCD_CS_PULSE_PER_BYTE=0`。

新增 `make pantest`（934B）：按说明书写入“TEST 1234 + 3 行 GB2312 黑方块 0xA1F6”，
再全屏清空，1 秒交替，同时 9600 串口打印 phase。屏在“黑块/空白”之间闪烁就说明
文本模式与数据通路都是好的；否则就是对接口/对比度（V0）/PSB 跳点的问题。

## 18. 点屏问题的最终根因：PSB 悬空

真机上“只有底色点阵、没有字”的**根因不是时序**：模块的 `PSB` 脚没焊/没接，
ST7920 把高阻输入判为高电平 → 进入**并口模式**，串行帧被忽略。把 PSB 焊到 GND
（串行模式）后立即正常。

排查过程保留的三个工具（都无 MOVX，AT89C52/STC 均可运行）：

| 目标 | 用途 |
| :--- | :--- |
| `make lcdtest` | 驱动 + 接线 + `P1=0xNN` 按键读数，938B |
| `make uarttest` | 9600 串口诊断：P3 回读判短路、按键值、8 种 CS/速度/极性组合扫描，1759B |
| `make pantest` | 按说明书初始化后写 “TEST 1234 + GB2312 黑方块”，1s 交替清屏，934B |

**今后遇到点屏问题先查三件事**：PSB 是否真的为 GND（万用表量模块脚 15 对地）、
V0 对比度、`/RST`(脚 17) 是否被拉高。软件侧现在与说明书一致：上电 >40ms → XRESET
低→高 → 30H/30H/0CH/01H/06H 各自满足 >100µs/>37µs/>100µs/>10ms，且每字节
`SETB CS … CLR CS`（`LCD_CS_PULSE_PER_BYTE=0` 可切回常高）。

## 19. 时间常量集中管理（`inc/timing.h`）

所有等待时间按“改了会不会坏”分层，写死数字不再散落在各模块：

| 层 | 宏 | 值 | 依据 / 风险 |
| :--- | :--- | :--- | :--- |
| **1. LCD 控制器**（不可缩短） | `LCD_POWER_ON_MS` | 40 | 说明书 5.5：上电到复位释放 >40ms |
| | `LCD_RESET_LOW_MS` | 2 | RST# 低脉冲宽度 |
| | `LCD_RESET_WAIT_MS` | 1 | 释放后 >100µs 才发第一条指令 |
| | `LCD_INIT_WAIT_MS` | 1 | 初始化指令之间 >100µs / >37µs |
| | `LCD_CLEAR_WAIT_MS` | 10 | 0x01 清屏 >10ms |
| | `LCD_CMD_WAIT_US` | 72 | 指令执行时间（清屏 1.6ms 单独处理） |
| | `LCD_BYTE_WAIT_MS` | 2 | 说明书 7.4 示例的字节间隔（仅联调镜像使用） |
| **2. 按键**（10ms tick） | `KEY_DEBOUNCE_MS` / `KEY_LONG_PRESS_MS` | 20 / 800 | 消抖 / 长按阈值 |
| **3. UI 提示**（可调手感） | `UI_FEEDBACK_TICKS` | 100 (1.0s) | 已掌握/已记错/已移除/已保留 |
| | `UI_MESSAGE_TICKS` | 150 (1.5s) | 已清空/词库为空/保存失败/已中止 |
| | `UI_INPUT_LOCK_TICKS` | 15 (150ms) | 判定后防误触 |
| **4. 联调镜像** | `TEST_FEEDBACK_TICKS` / `TEST_MESSAGE_TICKS` / `TEST_LOCK_TICKS` | 3 / 10 / 1 | 只给 `make sim` 的 s51 脚本加速 |
| | `TEST_PHASE_MS` / `TEST_KEY_POLL_MS` | 1000 / 100 | pantest 相位、uarttest 按键轮询 |

`make sim` 通过 `-DWORD_TESTER_FAST_TIMING` 选用第 4 层，`make` 与 `make simlcd` 都用真实时长。
