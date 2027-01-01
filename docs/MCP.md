# 用 AI 助手访问易语言工程

第一次使用，先决定助手要看什么。

| 需求 | 连接方式 |
| --- | --- |
| 查看编辑器里还没保存的代码，或让助手定位到某一行 | 在 IDE 里选择“由客户端启动（stdio）” |
| 客户端只让填一个服务地址 | 在 IDE 里选择“本机 HTTP 地址（只读）” |
| 不开 IDE 也要检查工程 | 让客户端启动 `ecc mcp --root`，指定工作目录 |

## 从 IDE 连接

1. 打开工程，选择“工具 → MCP 连接”。默认只读，共享内容包括未保存的源码、选区和输出。
2. **使用 stdio** 时，保留连接名 `default`，选择客户端，点“复制配置”，再点“开启共享”。按窗口里的提示把配置合并到客户端。客户端会按需启动服务，无需手动运行命令或指定端口。
3. **使用 HTTP** 时，点“开启并复制地址”。在客户端添加 Streamable HTTP 服务，粘贴完整地址。只接受本机连接，默认端口为 `37821`。端口被占用时可自行更换。如需配置文本，选择客户端后点“复制配置”，再确认开启共享。
4. 想下次直接使用，勾选“下次打开此工程时自动开启只读共享”后应用。设置只保存在本机。重新打开同一工程时，连接名或完整地址保持不变。切换工程会关闭旧连接。
5. 在客户端重新加载 MCP 服务。看到 `eyuyan_projects` 后，就可以让助手查询工程了。

两种方式选一种即可。多个窗口同时共享时，给每个窗口设置不同的连接名或端口。状态栏显示当前权限，单击可调整或停止共享。**停止共享**会同时取消该工程的自动共享。之后重新开启 HTTP 会生成新地址。

完整地址里含有访问码。只把它粘贴到可信的本机客户端，别提交到 Git 或贴在公开对话里。远程托管的助手无法直接连接电脑上的 `127.0.0.1`。

## 把配置交给客户端

IDE 会填入本机的程序路径或地址。有同名服务时只更新 `eyuyan`，不要覆盖其他配置。命令可在 macOS 和 Linux 终端或 Windows PowerShell 中执行一次。

| 客户端 | 使用“复制配置”得到的内容 |
| --- | --- |
| Codex | 合并 TOML 中的 `[mcp_servers.eyuyan]`，也可以选择 Codex CLI 执行注册命令 |
| Claude Code | 在终端执行注册命令，用 `claude mcp list` 查看状态 |
| VS Code | 在命令面板运行 `MCP: Open User Configuration`，合并到 `servers` |
| Cursor | 把服务合并到 MCP 设置中的 `mcpServers` |
| Gemini CLI | 合并到 `settings.json` 的 `mcpServers`，HTTP 地址使用 `httpUrl` |
| 其他客户端 | 选择通用 JSON，或分别填写程序、参数列表。支持 Streamable HTTP 的客户端也可以直接填地址 |

## 不开 IDE 使用磁盘工程

在要共享的目录里执行相应的命令。它只输出配置或注册命令，不会改动客户端设置。输出使用本机绝对路径，适合客户端没有继承终端 PATH 的情况。用 `ecc help mcp` 可在终端查看选项和示例。

```sh
ecc mcp config vscode --root .
ecc mcp config claude --root .
ecc mcp config json --root .
```

客户端名称支持 `vscode`、`claude`、`cursor`、`gemini`、`codex`、`codex-cli` 和 `json`。单独运行 `ecc mcp config vscode` 会生成连接 `--ide default` 的配置。

也可以在客户端新建 stdio 服务。程序填 `ecc` 的绝对路径，Windows 上选 `ecc.exe`。将 `mcp`、`--root` 和工作目录的绝对路径分别作为三个参数。以下示例假设 `ecc` 已加入客户端的 PATH，请替换示例目录。

```json
{
  "mcpServers": {
    "eyuyan": {
      "command": "ecc",
      "args": ["mcp", "--root", "/work/我的工程"]
    }
  }
}
```

加上 `--ide` 和 `default` 后，同一个服务还能读取已共享的 IDE。要让助手只访问窗口，去掉 `--root` 和后面的路径，保留 `--ide default`。

## 试一次

连上后，可以直接向助手发出这样的请求。

> 用 eyuyan_projects 列出工程。读取 @ide 当前选区，找到这里调用的子程序，再用 eyuyan_check 按 win32 检查整个工程。告诉我第一处错误，先别改代码。

磁盘工程将 `@ide` 换成列表返回的相对路径。自行开发客户端时，先调用 `tools/list` 获取当前可用的工具和参数。下面是三次 `tools/call` 的参数示例。

```json
{"name":"eyuyan_projects","arguments":{}}
{"name":"eyuyan_project","arguments":{"project":"@ide"}}
{"name":"eyuyan_check","arguments":{"project":"@ide","target":"win32"}}
```

## 修改、保存和构建

- **编辑**需要 stdio 参数 `--write`。编辑 `@ide` 还需手动勾选“允许修改源码和保存工程”。先用 `eyuyan_read` 获取 `version`，再用 `eyuyan_edit` 提交替换。行列从 1 开始，列按 UTF-16 计。
- **保存**时，窗口里的编辑可以撤销。用最新的 `revision` 调用 `eyuyan_save` 会保存工程的全部改动。磁盘源码的编辑直接写入文件，版本冲突时需要重新读取。
- **构建**需要 `--root` 和 `--build`。用 `eyuyan_build` 选择目标和工作目录下的新输出文件。工具不会运行产物。
- **撤销授权**时，停止 IDE 共享只会关闭窗口连接。要撤销目录访问、编辑或构建权限，请同步删除客户端配置里的相应参数并重启服务。只对可信工程开放写入和构建。

## 连不上时

- 找不到服务时，检查客户端使用的绝对路径。移动安装位置后，重新复制 stdio 配置。手动运行 `ecc mcp` 会等待协议输入，可按 Ctrl+C 退出。
- 列表里没有 `@ide` 时，检查状态栏和连接名。选择 HTTP 时请确认已开启共享，且地址包含端口后面的完整路径。
- 客户端能列出工具却没有编辑按钮时，确认当前使用 stdio，检查客户端参数和 IDE 窗口授权，再刷新工具列表。

更多设置可查阅 [MCP 传输协议](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports)、[Claude Code](https://code.claude.com/docs/en/mcp)、[VS Code](https://code.visualstudio.com/docs/agents/reference/mcp-configuration)、[Gemini CLI](https://geminicli.com/docs/tools/mcp-server/) 和 [Cursor](https://cursor.com/docs/context/mcp) 的使用说明。
