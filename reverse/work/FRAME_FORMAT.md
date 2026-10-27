# libgame.so 网络帧格式（静态反编译结论）

来源：`TK_Aescypt`… 同批分析，函数地址为 ELF vaddr（`llvm-nm` 值），REA/Ghidra 中可加 `0x100000` 或直接用原值。
所有结论均为反编译原文推导，非猜测。

## 1. 帧结构

```
+--------+--------+--------+--------+--------+---------------
| len    | flag   | cmd_id          | payload ...
| u16 BE | u8     | u16 BE          |
+--------+--------+--------+--------+--------+---------------
   2B        1B        2B
```

| 字段 | 写入者 | 说明 |
|---|---|---|
| `len` | `SerBuffer::WriteBegin` 预留 2 字节，`SerBuffer::WriteEnd` 回填 | **整包字节数**（含头），大端 |
| `flag` | 业务代码 `WriteUINT8(buf, 0)` | 观察到的值恒为 `0x00`（疑似"未压缩/版本"标志） |
| `cmd_id` | 业务代码 `WriteUINT16(buf, 0x....)` | 命令号，大端 |
| `payload` | `WriteUINT8/16/32/64`、`Write(void*,n)` | 见下 |

### 证据（反编译原文）

`SerBuffer::WriteEnd()` @ `0x1128a40`：
```c
uVar1 = ByteOrder::SwapInt16((short)end - (short)begin);   // 总长，BE
**(undefined2 **)(this + 8) = uVar1;                       // 回填到缓冲区首 2 字节
```

`SerBuffer::Write(void const*, uint)` @ `0x11288e8`：
```c
uVar1 = ByteOrder::SwapInt16((ushort)param_2);   // 长度，BE
*(undefined2 *)(lVar2 + uVar4) = uVar1;          // 先写 2 字节长度
memcpy(buf + uVar4 + 2, param_1, param_2);       // 再写内容（无结尾 NUL）
```
→ 变长数据 = `[u16 BE len][bytes]`，字符串同样走这条路径。

`SerBuffer::WriteUINT32()` @ `0x1128ba4` 等：全部先 `ByteOrder::SwapInt32/16` 再写入 →
**所有整数一律大端（网络序）**。

`cocos2d::extension::SocketClient::Send()` @ `0x1129d70`：
```c
uVar2 = (ushort)*(byte *)(lVar3 + 3) * 0x100 + (ushort)*(byte *)(lVar3 + 4);  // 读偏移 3、4
CCLog(">>> proto sent %d, expect rev %d", uVar2, *(ushort *)(param_1 + 0x20));
```
→ 客户端自己也按 `buf[3..4]` 取命令号，与上面的布局一致。

## 2. 应答约定：请求 cmd + 1

`TK_GroupData::cs_doublematch_update_lineup` @ `0x1d885ac` 结尾：
```c
SerBuffer::WriteEnd(this_02);
*(undefined2 *)(this_01 + 0x20) = 0x52d9;          // 期望的响应命令号
SocketClient::Send(SocketClient::getInstance(), (SocketRequest *)this_01);
```
请求写的是 `0x52d8`，期望响应 `0x52d9` —— **成对分配：偶数请求 / 奇数应答**（`0x52d8` → `0x52d9`）。
`SocketClient::Send` 里那句 `expect rev %d` 打印的就是这个值，`dispatchResponseCallbacks` 用它匹配 `registerResponseObject(cmd, ...)` 注册的回调。

## 3. 完整样例：`cs_doublematch_update_lineup`

```c
SerBuffer::WriteBegin(buf);            // [len 占位]
SerBuffer::WriteUINT8 (buf, 0x00);     // flag
SerBuffer::WriteUINT16(buf, 0x52d8);   // cmd
SerBuffer::WriteUINT16(buf, arrayCount);
for each item:
    SerBuffer::WriteUINT64(buf, gerID);   // 精灵唯一 ID
    SerBuffer::WriteUINT32(buf, field);   // 某字段（lVar10+0x18）
    // 其余字段在 CCLog 前后被优化掉，只剩日志
SerBuffer::WriteEnd(buf);              // [len 回填 = 整包长度]
```

## 4. 发送侧行为（多线程）

`SocketClient::Send()`：
1. `lazyInitThreadSemphore()` 确保信号量
2. 调 `SocketRequest` 的虚函数（vtable +0x20，通常是 `setResponseCallback`/序号赋值）
3. `pthread_mutex_lock` → `CCArray::addObject(g_SocketRequestQueue, req)` → `pthread_mutex_unlock`
4. `sem_post(g_pSem)` 唤醒发送线程

→ **UI 线程只负责把请求塞进队列**，真正的 socket 写入在独立线程；调试时断点应设在发送线程消费队列的位置，而不是 `Send()` 里。

## 5. 复现一份合法请求包（Python 骨架）

```python
import struct
def build(cmd: int, payload: bytes, flag: int = 0) -> bytes:
    body = bytes([flag]) + struct.pack(">H", cmd) + payload
    total = 2 + len(body)
    return struct.pack(">H", total) + body
```
（`len` 含 2 字节长度字段本身；若目标端校验不符，改成 `total = len(body)` 试一次即可确认）

## 6. 未解项 / 下一步

- `kind == 1`（zlib）分支只静态读过，没有实测样本：解压后仍需 `[1 字节][cmd u16]` 前缀，
  暂不需要，服务端一律用 `kind = 0`
- `cmd_id` 全表已由 `protocol.yaml` 覆盖（1,354 条），无需再从调用点扫
- 未观察到 CRC/校验和字段：`WriteEnd` 只写长度，没有 checksum

## 7. 收包侧是另一种帧头（服务端 → 客户端）★ 2026-10-26 真机确证

发送侧用 `[u16 len][u8 flag][u16 cmd]`，**收包侧不用同一个布局**。
`SocketClient` 的 recv 线程体在 `0x112ac98`，它调 `0x112a744` 读一帧：

```
112a7b4: recv(fd, buf, 4, 0)        ; 先读 4 字节
112a8b4: w26 = (b0<<24)|(b1<<16)|(b2<<8)|b3   ; 当成 u32 BE 总长
112a8dc: if (w26 <= 4) -> 空包
112a8e4: 再读 w26-4 字节（分 1024 一段）
112a96c: b = buf[0];  if (b == 1) -> 0x112abc0（zlib 分支）
112a984: cmd = (buf[1]<<8)|buf[2]             ; 1 字节 kind + u16 cmd
112a9b4: new SocketResponse（0x40B），strh cmd,[+0x20]
112aa84: SerBuffer::Write(buf, len)            ; 包一层 [u16 len] 前缀
```

所以 **服务端 → 客户端** 的帧是：

```
+----------+--------+--------+---------+
| total    | kind   | cmd_id | payload |
| u32 BE   | u8     | u16 BE |         |
+----------+--------+--------+---------+
     4B        1B       2B
```

| 字段 | 说明 |
|---|---|
| `total` | **含自身 4 字节**：`7 + payload` |
| `kind` | `0` = 明文；`1` = zlib（其后是 `[u32 BE 解压后长度][deflate 数据]`）|
| `cmd_id` | 应答 = 请求 cmd + 1 |

### 为什么以前一直不通

我们把回包按发送侧布局发（`00 08 00 30 0e ...`），客户端读成
`total = 0x00080030`，于是去收 0x8002c 字节，`recv` 只拿到 EAGAIN →
日志 `error get 327719`，帧永不进分发器。`327719 = 0x00050027` 正是
**心跳回包**前 4 字节按 u32 解释的值 —— 这个数字早就在日志里出现过，只是当时
被当成了普通错误码。

### handler 看到的缓冲区

`SerBuffer::Write` 会先写 `[u16 BE len]`，所以 handler 里的读取顺序是
`SkipUINT16`（长度前缀）→ `SkipUINT8`（kind）→ `ReadUINT16`（cmd）→ payload，
这与 `SocketHeartBit::onServerMsgRecv`（`0x112b5a8`）和
`TK_LayerFirstLogin::onServerMsgRecv`（`0x1d07d04`）的开头完全一致。

```
客户端 send : [u16 len][u8 flag][u16 cmd][payload]     （flag 恒 0）
服务端 send : [u32 len][u8 kind][u16 cmd][payload]     （kind 0=明文）
```

### 另外两条实测事实

- **心跳回包必须带 `u32 服务器时间`**：`SocketHeartBit::onServerMsgRecv` 在
  `0x112b6bc` 读 `UINT32`，为 0 就打 `server time < 0: %d`，丢心跳计数到上限后
  切 `TK_SceneReconnect`。早期"回空载荷"的结论是在旧帧头下得出的，作废。
- **`proto rev %d` 是 recv 线程打的**（`0x112a9a8` 处的 `CCLog`），不是
  `testResponse` 打的。看到这行就说明切帧成功。

