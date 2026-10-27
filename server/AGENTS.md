# pkq-server

C++20 实现的《去吧皮卡丘 / 热血精灵王》兼容服务端骨架。
协议与数据格式来自对 `libgame.so` 的静态逆向（见 ../rea-apk/work/FRAME_FORMAT.md）。

## 构建 / 测试

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build -j
./build/pkq-server --port 12380          # 启动
python3 tools/test_client.py 12380       # 协议冒烟测试
ctest --test-dir build --output-on-failure
```

## 约定
- 帧格式（两个方向不同）：
  - 请求 `C->S`：`[u16 BE len][u8 flag][u16 BE cmd][payload]`
  - 应答 `S->C`：`[u32 BE len][u8 kind][u16 BE cmd][payload]`（kind 0 = 明文；总长含自身 4 字节）
- 应答命令号 = 请求命令号 + 1
- 整数一律大端；变长字段 `[u16 BE len][bytes]`（无 NUL）
- 代码风格：Google C++ Style，C++20，无裸 new/delete
