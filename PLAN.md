# 基于 STC89C52RC + ST7920 12864 的单词记忆器开发计划

> 硬件基线：11.0592 MHz 12T、ST7920 12864（内置 GB2312 字库，三线同步串行）、
> 4 按键、4KB 片内 EEPROM（8 扇区 ×512B）。
>
> 旧版 LCD1602 交付说明存档于 [PLAN.1602.md](PLAN.1602.md)；UI/交互硬性要求见
> [SPEC.12864.md](SPEC.12864.md)（原 `PLAN.1.md`）。

## 1. 目标

- 4 行 × 16 DDRAM 字节的中文背词界面：主菜单 / 阶段A / 阶段B / 错词本 / 结算 / 串口导入。
- GB2312 显示（半角 1 字节、汉字 2 字节），严格宽度截断、汉字不拆、补空格到 16 字节。
- 只在初始化清屏一次；翻页只重写变化行（行缓存 + 差异刷写），无可见闪烁。
- 掉电保存进度、错词本、动态词库；导入失败保留旧词库。

## 2. 硬件与引脚

| 外设 | 引脚 | 说明 |
| :--- | :--- | :--- |
| 12864 CS / SID / SCLK | `P2.0` / `P2.1` / `P2.2` | 三线串行，`PSB` 接低电平选择串口模式 |
| 按键 UP / DOWN / OK / Cancel | `P1.0` / `P1.1` / `P1.2` / `P1.3` | 低电平有效；键序只定义在 `inc/common.h` |
| UART RXD / TXD | `P3.0` / `P3.1` | 9600 8N1，Timer2 波特率（`RCAP2=0xFFDC`） |

## 3. EEPROM 布局（4KB = 8 扇区，基址随芯片程序空间变化）

| 地址（基址 + 偏移） | 用途 | 记录 |
| :--- | :--- | :--- |
| `+0x000–0x3FF` | 持久状态日志（错题位图 + 进度设置），2 扇区滚动 | 16B/槽，32 槽/扇区 |
| `+0x400–0x9FF` | 词库 Bank0（3 扇区） | 46B/槽，11 槽/扇区 = 33 槽 = 32 数据槽 + 1 库头 |
| `+0xA00–0xFFF` | 词库 Bank1（3 扇区） | 同上，导入写入，`END` 后才切换 |

- 基址：STC89C52RC(8K)=`0x2000`、STC89C54RD+(16K)=`0x4000`、STC89C58RD+(32K)=`0x8000`
  （`inc/iap_eeprom.h` 的 `EEPROM_BASE`，可用 `make EEPROM_BASE=...` 覆盖）。
- 记录格式沿用 `eeprom_record`：`reserve(1) + payload + CRC16(2) + commit(1)`。
- `Word` 载荷 42B：`spelling[17] + part[4] + meaning[21]`（释义 ≤20 字节，按 16 字节自动分页）。
- 库头：`magic, generation, count, valid[4]`；启动选 generation 较新且 CRC 正确的 Bank。
- 容量：内置 12 词（`inc/vocab_builtin.h`）+ 动态 32 词 = 44；导入提交后清空错题本（索引已变）。

## 4. 软件结构

```text
inc/common.h          引脚/键位/显示几何常量
inc/lcd12864.h        ST7920 三线底层（cmd/data/set_line/write_row）
inc/display.h         4x16 行缓存 + 差异刷新
inc/key.h             4 键短按/长按事件
inc/vocab.h           词库、双 Bank、选词评分、错词本、导入
inc/error_log.h       错题位图（与进度共用一条 16B 状态记录）
inc/settings.h        菜单/模式/词位/页码
inc/serial_vocab.h    A5 帧导入协议
inc/timer.h           Timer0 10ms 时基 + tick 计数 + 精确 delay
inc/ui_text.h         [生成物] GB2312 界面文案，源 data/ui_text.utf8.h
inc/vocab_builtin.h   [生成物] 内置词库，源 data/vocab.csv
src/*.c               对应实现；main.c 为 6 态状态机
tools/vocab_gen.py    CSV(UTF-8) -> 内置词库头文件（纯 ASCII \xNN）
tools/ui_gen.py       UTF-8 文案 -> GB2312 头文件
tools/vocab_import.py 串口烧库工具（A5 帧 + 停等 ACK）
tools/check_encoding.py  源码编码守卫（非 UTF-8 必须是合法 GB2312）
tools/check_sim_ui.py    s51 仿真 UI 端到端校验
tools/host_protocol_test.c / host_stubs.c  导入协议与双 Bank 的主机测试
```

## 5. 资源实测与芯片决策（阻塞项）

`make sim`（UI + 题库逻辑，去掉 EEPROM/串口）与 `make CODE_SIZE=16384`（完整真机固件）实测：

| 构建 | ROM | XRAM | 内部 RAM |
| :--- | ---: | ---: | :--- |
| `make sim` | 7007 / 8192 | 184 / 256 | 栈 82B |
| 完整真机固件 | **11295 / 8192（超 3103B）** | 254 / 256 | 栈 99B，无空闲 |

分模块（真机）：main 3244、vocab 2417、serial_vocab 959、error_log 942、
eeprom_record 607、iap 290、uart 261、lcd12864 328、display 252、key 230、timer 180，
另有 CONST 837。

**结论：STC89C52RC 的 8KB Flash 装不下 SPEC 的功能集。** 即使完全去掉串口导入，
“界面 + 掉电持久化”也已约 8.5KB；SDCC 相对 Keil C51 的代码密度更低，压缩空间不足以
再挤出 3KB。需要下面之一：

1. **换 STC89C54RD+（16K Flash / 1KB RAM / 4K EEPROM）** —— 推荐。引脚、封装、晶振完全兼容，
   固件 11.3K 直接放得下，RAM 也从 512B 升到 1280B，XRAM 紧张一并解决。
   只需 `make CODE_SIZE=16384 EEPROM_BASE=0x4000`（EEPROM 基址按选型表随程序空间末尾移动）。
2. 换 STC89C58RD+（32K）：`CODE_SIZE=32768 EEPROM_BASE=0x8000`，余量更大。
3. 守住 8K：必须砍掉串口导入（约 -2.1KB）并进一步精简界面/持久化，功能与 SPEC 不符，不推荐。

## 6. 构建与工具

- `make`：真机固件（默认 `CODE_SIZE=8192 EEPROM_BASE=0x2000`；当前会报 ROM 不足）。
- `make CODE_SIZE=16384 EEPROM_BASE=0x4000`：RD+ 芯片构建。
- `make sim`：仿真固件（编译掉 EEPROM/串口；仍需 8052 的 256B XRAM，与真机一致），
  双开关保留的原因：uCsim 无法模拟片内 EEPROM。
- `make vocab` / `make ui`：重新生成 `inc/vocab_builtin.h` / `inc/ui_text.h`（生成物已入库）。
- `make check-encoding`、`make hosttest`、`python3 tools/check_sim_ui.py`。
- 门槛：ROM ≤ 芯片容量 - 400B、XRAM ≤ 240B、内部 RAM 栈 ≥ 64B。

## 7. 交互

- 菜单：上下移动，OK 进入，Cancel 无效（本机无电池，无休眠）。
- 阶段A：OK 翻面，上下切词，Cancel 回菜单。
- 阶段B：OK 掌握并跳词，Cancel 短按记错并跳词，Cancel 长按回菜单且不记错；
  上下仅在释义多页时翻页；评判后 300ms 提示，期间忽略按键。
- 错词本：OK 移除当前词（索引不变、末尾回绕），Cancel 短按保留，Cancel 长按回菜单；
  清空后提示并回菜单。
- 结算：OK 重测本轮，Cancel 回菜单。
- 菜单第 4 项“清空/设置”当前实现为一键清空错词本。
- 从菜单再次进入背词会接着上次的词位继续（之前的词按“已掌握”计入本轮统计）。

## 8. 串口导入协议

```text
A5 | TYPE | LEN | PAYLOAD[LEN] | CRC16_LO | CRC16_HI      (CRC 覆盖 TYPE..PAYLOAD)
01 HELLO  len 0
02 BEGIN  len 2  = count
03 RECORD len 44 = index(2) + Word(42)
04 END    len 0  (提交)
05 ABORT  len 0
应答：06 ACK ；15 + 原因码（F 格式 / C CRC / N 空间不足 / S 保存失败 / T 序号 / A 未开始）
```

- CRC16-CCITT（poly 0x1021，init 0xFFFF）。
- 全程写非活动 Bank；`END` 写库头是唯一提交点。ABORT/超时/掉电时旧词库保持不变。
- IAP 擦扇区在临界区内阻塞数十毫秒，主机必须收到 ACK 才发下一帧（`tools/vocab_import.py` 即停等）。
- 用法：`python3 tools/vocab_import.py --port COM3 data/vocab.csv`；`--dry-run` 可离线检查帧。

## 9. 词库与文案工具

- `data/vocab.csv`（UTF-8）：`word,part,meaning`。校验：单词 1–16 半角 ASCII、词性 1–3、
  释义 GB2312 可编码且 ≤20 字节；分页按 16 字节自动切、不拆汉字。
- `make vocab` 生成纯 ASCII 的 `inc/vocab_builtin.h`（`\xNN` 转义，规避 C 十六进制转义吞字符）。
- `data/ui_text.utf8.h` → `make ui` 生成 GB2312 的 `inc/ui_text.h`，并校验每条文案 ≤16 字节。
- 生成物入库，没装 Python/iconv 的机器也能 `make`。

## 10. 测试与验收状态

已通过：

- `make sim` + `python3 tools/check_sim_ui.py`：18 屏端到端校验，覆盖菜单、阶段A/B、
  上下切词、释义两页翻页、掌握/记错、错词本计数/移除/清空、断点续测、结算页与 100% 正确率。
- `make hosttest`：HELLO/BEGIN/RECORD/END 全通、CRC 错帧 NAK、超容量 NAK、
  ABORT 后旧词库不受影响（重新 `vocab_init` 验证）、记录不全时 END 被拒。
- `make check-encoding`：`inc/ui_text.h` 是合法 GB2312，其余源码纯 ASCII。

待真机（在芯片决策后）：

- 4 行中文显示、行宽 16 字节、汉字不跨行拆分、偶地址对齐、连续刷新无残影。
- 20ms 消抖 / 800ms 长按 / 长按不误短评、300ms 提示时序。
- EEPROM 掉电：状态日志扇区回收、写库头瞬间断电、导入过程中断电。
- 导入全过程：拔线、超时、CRC 错、满库。
