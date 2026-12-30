# PKQGO Rebuild

《去吧皮卡丘》核心玩法闭环的自建实现：C++20 服务端 + Cocos Creator 3.8 / TypeScript 跨端客户端（Web、原生 Android APK、微信小游戏），支持模块化玩法插拔。

## 目录结构

```text
server/       C++20 服务端（Google C++ 风格，CMake + Ninja）
client/       TypeScript 客户端 monorepo（packages / features / apps）
tools/        Python 离线配表、资源转换与 CI 检查工具
scripts/      测试与本地运行脚本
deploy/       部署与反向代理配置示例
docs/         产品需求、任务拆分与编码规范
```

## 工程文档

- [产品需求文档（PRD）](./docs/PRD.md)
- [实现任务拆分与评审规范](./docs/TASKS.md)
- [C++ 编码规范](./docs/CODING_STANDARDS.md)
