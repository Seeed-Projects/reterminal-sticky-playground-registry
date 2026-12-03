# 贡献固件

本指南面向 Sticky Playground **Firmware** 页面的固件贡献。一份完整的社区固件贡献
通过审核后，会在该页面生成一张固件卡片，并进入由 Seeed 网站提供的浏览器烧录页面。
如果你想分享 3D 打印外壳或支架，请阅读[贡献 3D 打印设计](contributing-printables.zh-CN.md)。

在作者网站完成使用流程的 Sticky 配套工具或安装平台，可申请[社区外链项目](community-external-projects.zh-CN.md)。
这条路径通过官网表单或手动 PR 提交卡片资料、实拍图和完整申请说明，由维护者审核项目与目标网站。

贡献者可以选择提交完整可编译源码，也可以只提交经过验证的固件包并提供上游源码
链接。源码模式由 GitHub Actions 自动编译并整理固件。两种方式都需要项目信息、展示
图片和实机测试记录。Sticky 私有网站只读取经过审核并锁定版本的公开仓库内容，再生成
卡片和烧录页。

## 五分钟通道：官网表单

已经有编译好的 `.bin` 时，[Firmware 页面](https://www.seeedstudio.com/sticky/playground/firmware/)
上的 **用表单提交** 会打开一个短表单：固件名称、分类、简介、版本、许可证、
项目主页、一张照片，以及固件文件。可以交一份从 `0x0` 写入的合并镜像，也可以按
Playground 上已有固件包最常见的偏移（`0x0`、`0x8000`、`0xE000`、`0x10000`）上传分开的文件。
提交服务会写好 `firmware.json`、`README.md`、`assets/preview.<ext>` 和
`firmware/<version>/`，并打开 pull request。页面随后给出 PR 链接。不需要 GitHub
账号，不需要 git，也不需要写 JSON。

同一个表单也可以为已上线的固件发布新版本或增加多语言分支。选择 **更新已有固件** 并选中卡片：对于常规单包固件，保持默认的 **发布新版本（直接升级主固件）**，填写新版本号、勾选真机实测确认并上传固件包，服务会直接写入 `firmware/<version>/manifest.json` 并排在版本列表最前面；需要区分多语言包等不同分支时，可点选现有分支或新增分支写入 `firmware/<version>/<variant>/`，并确保最新版本包含默认首分支。审核单尚未合并前，勾选 **覆盖我正在审核中的同版本提交** 即可原地替换更新同一审核单，也可展开折叠项同步更新简介、链接或真机实拍图。填写的提交者与项目作者不同时，会标记为需要项目作者确认。版本号包含 `beta`、`rc` 或 `alpha` 时按测试版发布，其余版本按稳定版发布。

需要 GitHub Actions 编译的源码贡献、官方固件，以及由 Registry 从源码构建的固件，仍走
下面的手动流程。如果你更习惯自己准备文件，或想看清表单最终写出哪些文件，请继续往下读。

外部工具或安装平台可以在同一个表单中选择「外链项目」，填写
[完整申请说明](community-external-projects.zh-CN.md)，上传真实 Sticky 照片。
提交服务会生成待维护者审核的社区草稿条目和 PR。

英文指南请查看 [contributing-firmware.md](contributing-firmware.md)。
两类贡献共用的审核与发布流程见 [CONTRIBUTING.zh-CN.md](../CONTRIBUTING.zh-CN.md)。

## 目录

- [五分钟通道：官网表单](#五分钟通道官网表单)
- [贡献完成后，用户会得到什么](#贡献完成后用户会得到什么)
- [PR 必须提供的文件](#pr-必须提供的文件)
- [创建一份贡献](#创建一份贡献)
- [firmware.json](#firmwarejson) 及其[字段说明](#字段说明)
- [两种贡献方式](#两种贡献方式)：[源码模式](#源码模式) 或 [仅固件包](#仅固件包)（含 [manifest.json 说明](#仅固件包的-manifestjson)）
- [Sticky 官方固件更新](#sticky-官方固件更新)
- [源码模式要求](#源码模式要求)
- [可选的本地编译](#可选的本地编译)
- [本地自动检查](#本地自动检查) 及[常见校验报错](#常见校验报错)
- [提交 pull request](#提交-pull-request)
- [真实设备测试](#真实设备测试)
- [PR 审核和自动编译](#pr-审核和自动编译)
- [合并后如何进入 Sticky 官网](#合并后如何进入-sticky-官网)
- [更新已有固件](#更新已有固件)
- [固件变体](#固件变体)
- [PR 提交前清单](#pr-提交前清单)

## 贡献完成后，用户会得到什么

一份正式发布的 `mode: flash` 社区固件会形成下面这条用户流程：

1. 用户打开 Sticky Playground。
2. 用户点击社区固件卡片。
3. 用户在 Sticky 网站查看固件版本和安装说明。
4. 用户通过 USB 连接 reTerminal Sticky。
5. 用户点击 **Flash Now**，直接在浏览器中完成烧录。

公开 Registry 保存可安装固件包，以及完整源码或上游源码地址；Sticky 网站负责页面
样式、USB 串口连接、烧录界面、域名和正式部署。

一句话总结：贡献者交付完整固件，用户留在 Sticky 网站里直接烧录。
`mode: external` 卡片则打开审核后的项目网站，用户按[外链项目指南](community-external-projects.zh-CN.md)中记录的流程使用工具。

## PR 必须提供的文件

每个项目在 `firmwares/` 下建立一个独立目录，并从下面两种目录结构中选择一种。

源码模式：

```text
firmwares/
  my-firmware/
    firmware.json
    README.md
    assets/
      preview.jpg
      logo.svg  # 可选
    source/
      CMakeLists.txt
      sdkconfig.defaults
      main/
      components/
      LICENSE
```

仅固件包模式：

```text
firmwares/
  my-firmware/
    firmware.json
    README.md
    assets/
      preview.jpg
      logo.svg  # 可选
    firmware/
      1.0.0/
        manifest.json
        bootloader.bin
        partition-table.bin
        my-firmware.bin
```

| 文件或目录 | 作用 |
|---|---|
| `firmware.json` | 保存卡片文案、作者、兼容性、编译方式和固件版本 |
| `README.md` | 说明固件功能、操作方式、环境要求和实机测试结果 |
| `assets/logo.*` | 合作伙伴条目使用的官方标识；社区条目可按需提供项目标识 |
| `assets/preview.*` | 社区条目使用 Sticky 实机照片或截图；合作伙伴条目使用官方 Logo |
| `source/` | 源码模式使用的可编译工程 |
| `source/LICENSE` | 本地提交源码对应的许可证 |
| `firmware/<version>/manifest.json` | 仅固件包模式使用的烧录清单 |
| `firmware/<version>/*.bin` | 仅固件包模式提交的可烧录文件 |

目录名和 `firmware.json` 中的 `id` 必须使用相同的小写连字符格式，例如
`weather-dashboard` 或 `sticky-2048`。

`firmwares/<firmware-id>/assets/` 下的图片支持 `.png`、`.jpg`、
`.jpeg`、`.webp` 和静态 `.svg` 格式。社区条目使用 Sticky 实机照片或截图作为
预览图。经过协调的合作伙伴条目可以让 `assets.logo` 与 `assets.preview` 指向同一份
官方 Logo。

一句话总结：源码模式交源码给 Action 生成固件；仅固件模式直接提交可烧录文件。

## 创建一份贡献

先把本地 `main` 同步到上游最新，这样贡献使用的目录结构与 Registry 当前读取的一致：

```bash
# 每个克隆只需执行一次
git remote add upstream https://github.com/Seeed-Projects/reterminal-sticky-playground-registry.git
git pull --no-ff upstream main
```

在仓库根目录执行：

```bash
cp -R firmwares/_template firmwares/my-firmware
```

按下面的顺序准备：

1. 修改目录名和 `firmware.json.id`。
2. 社区条目填写作者署名；合作伙伴条目填写经过确认的官方项目链接。
3. 在项目 README 和 `firmware.json` 中提供上游源码地址与许可证名称。
4. 社区条目加入 Sticky 实机效果图；合作伙伴条目加入官方 Logo。
5. 选择源码模式时，加入 `source/`、`build` 配置和 `sourceBuild: true`。
6. 选择仅固件包模式时，把经过测试的固件包放入 `firmware/<version>/`。
7. 运行 Registry 测试和校验。
8. 把这套固件烧录到真实 reTerminal Sticky 上测试。
9. 提交 Pull Request，并写清测试结果。

一句话总结：准备项目资料和所选交付方式需要的文件后，再进入审核。

## firmware.json

普通第三方贡献统一使用：`"group": "community"`、
`"catalogSection": "community"`、`"mode": "flash"`。
经过审核的外部使用流程使用 `"mode": "external"`，并按照[社区外链申请指南](community-external-projects.zh-CN.md)填写资料。

```json
{
  "schemaVersion": 1,
  "id": "my-firmware",
  "name": "My Firmware",
  "group": "community",
  "catalogSection": "community",
  "category": "productivity",
  "mode": "flash",
  "status": "experimental",
  "summary": "Turn Sticky into a focused information display.",
  "description": "My Firmware provides a local information display with touch controls and an offline data source.",
  "author": {
    "name": "Project author or team",
    "url": "https://github.com/example"
  },
  "origin": {
    "name": "Project repository",
    "url": "https://github.com/example/my-firmware"
  },
  "source": {
    "url": "https://github.com/example/my-firmware",
    "license": "MIT",
    "path": "source"
  },
  "support": {
    "url": "https://github.com/example/my-firmware/issues"
  },
  "documentationUrl": "https://github.com/example/my-firmware#readme",
  "compatibility": {
    "devices": ["reterminal-sticky"],
    "notes": "Tested on reTerminal Sticky production hardware."
  },
  "assets": {
    "preview": "assets/preview.jpg",
    "previewAlt": "My Firmware running on reTerminal Sticky"
  },
  "tags": ["dashboard", "offline"],
  "build": {
    "system": "esp-idf",
    "version": "v5.4",
    "target": "esp32s3",
    "projectPath": "source"
  },
  "flash": {
    "versions": [
      {
        "version": "1.0.0",
        "channel": "experimental",
        "sourceBuild": true
      }
    ],
    "notes": [
      {
        "title": "Device connection",
        "description": "Connect reTerminal Sticky with a USB data cable and use desktop Chrome or Edge."
      }
    ]
  }
}
```

### 字段说明

`firmware.json` 是一个严格的 JSON 对象：下面每个键要么必填要么可选，
**出现任何其他键都会导致校验失败**。正式定义见
[`schemas/firmware.schema.json`](../schemas/firmware.schema.json)。社区贡献按
“社区填法”一列填写；合作伙伴和官方条目由 Seeed 协调维护。

#### 身份与目录位置

| 字段 | 类型 | 必填 | 限制 | 社区填法 / 填什么 |
|---|---|---|---|---|
| `schemaVersion` | 整数 | 是 | 必须是 `1` | `1` |
| `id` | 字符串 | 是 | 2–64 字符，`^[a-z0-9]+(?:-[a-z0-9]+)*$` | 与目录名相同，例如 `sticky-2048` |
| `name` | 字符串 | 是 | 1–80 字符 | 网站上的卡片标题 |
| `group` | 字符串 | 是 | `official`、`partner`、`community` | `community` |
| `catalogSection` | 字符串 | 是 | `official`、`platform`、`community`、`draft` | `community`。`draft` 的卡片不会发布 |
| `category` | 字符串 | `community` 必填 | `ereader`、`productivity`、`writing`、`personal`、`health`、`weather`、`finance`、`tools`、`fun`、`smart-home`、`other` | 决定卡片出现在哪个筛选项下，见下表 |
| `mode` | 字符串 | 是 | `flash`、`external`、`template`、`download` | `flash` 用于站内烧录，`external` 用于经过审核的社区外部使用流程；其他模式由维护者协调 |
| `status` | 字符串 | 是 | `experimental`、`beta`、`stable` | 项目成熟度，显示为徽标 |
| `summary` | 字符串 | 是 | 1–140 字符 | 标题下方的一句话 |
| `description` | 字符串 | 是 | 1–800 字符 | 两三句话：做什么、需要哪些服务、用户会得到什么 |
| `tags` | 字符串数组 | 否 | 最多 6 项，每项 1–32 字符，不重复 | 短标签，例如 `offline`、`wifi`、`touch` |

社区固件分类：

| 值 | 筛选项名称 | 适用范围 |
|---|---|---|
| `ereader` | eReader | 图书、文章、文档阅读器 |
| `productivity` | Productivity | 待办、日历、笔记、计时器、工作看板 |
| `writing` | Writing | 手写或键入笔记、日记与写作工具 |
| `personal` | Personal | 习惯打卡、礼拜时间、日记、个人提醒 |
| `health` | Health | 健康、运动、睡眠与健康记录 |
| `weather` | Weather | 天气、空气质量、潮汐、预报 |
| `finance` | Finance | 行情、持仓、预算 |
| `tools` | Tools | 实用工具、计算器、换算、设备诊断 |
| `fun` | Fun | 游戏、艺术、玩具、趣味显示 |
| `smart-home` | Smart Home | Home Assistant、传感器、控制、在家检测 |
| `other` | Others | 以上分类都不适用的固件 |

#### 署名与链接

| 字段 | 类型 | 必填 | 限制 | 填什么 |
|---|---|---|---|---|
| `author.name` | 字符串 | `community` 必填 | 1–80 字符 | 卡片上显示的作者或团队名 |
| `author.url` | 字符串 | 否 | HTTPS 网址 | 点击名字时打开的主页或项目页 |
| `origin.name` | 字符串 | 否 | 1–80 字符 | 固件来源的显示名，例如 `Project repository` 或某个社区名 |
| `origin.url` | 字符串 | 否 | HTTPS 网址 | `origin.name` 的链接 |
| `source.url` | 字符串 | 是 | HTTPS 网址 | 上游源码仓库，两种贡献方式都要填 |
| `source.license` | 字符串 | 仅固件包必填 | 1–80 字符 | SPDX 风格的许可证标识，如 `MIT`、`GPL-3.0`、`Apache-2.0` |
| `source.path` | 字符串 | 源码模式必填 | 目录内的相对路径，通常是 `source` | 存放工程的目录；Arduino 用 sketch 的名字 |
| `support.url` | 字符串 | 是 | HTTPS 网址 | 用户反馈问题的地方，通常是 issue 页面 |
| `documentationUrl` | 字符串 | 否 | HTTPS 网址 | 用户文档，通常是上游 README |

#### 兼容性与图片

| 字段 | 类型 | 必填 | 限制 | 填什么 |
|---|---|---|---|---|
| `compatibility.devices` | 数组 | 是 | 必须恰好是 `["reterminal-sticky"]` | 固定写 `["reterminal-sticky"]` |
| `compatibility.notes` | 字符串 | 否 | 最长 400 字符 | 测试过的硬件版本、需要的配件、已知限制 |
| `assets.preview` | 字符串 | 是 | `assets/<文件>.(png\|jpg\|jpeg\|webp\|svg)`，≤ 5 MB | 固件运行中的真实 Sticky 截图或照片 |
| `assets.previewAlt` | 字符串 | 是 | 1–180 字符 | 一句话描述预览图 |
| `assets.logo` | 字符串 | 否 | 同上格式，≤ 1 MB | 可选的项目标识。合作伙伴条目在这里和 `preview` 都使用官方 logo |

#### 编译设置（仅源码模式）

| 字段 | 类型 | 必填 | 限制 | 填什么 |
|---|---|---|---|---|
| `build.system` | 字符串 | 是 | `esp-idf`、`platformio` 或 `arduino` | 项目本来在用的编译系统 |
| `build.version` | 字符串 | 仅 ESP-IDF | 最长 64 字符，`^[A-Za-z0-9][A-Za-z0-9._-]*$` | 项目使用的 ESP-IDF 版本：`v5.4`、`v5.3.2`、`latest` |
| `build.target` | 字符串 | 仅 ESP-IDF | 最长 40 字符 | `esp32s3`（reTerminal Sticky 使用 ESP32-S3） |
| `build.environment` | 字符串 | 仅 PlatformIO | 最长 64 字符，`^[A-Za-z0-9][A-Za-z0-9._-]*$` | `platformio.ini` 里的环境名，不带 `env:` 前缀 |
| `build.profile` | 字符串 | 仅 Arduino | 最长 64 字符，`^[A-Za-z0-9][A-Za-z0-9._-]*$` | `sketch.yaml` 里的配置档名称 |
| `build.projectPath` | 字符串 | 是 | 相对路径 | 与 `source.path` 相同 |

每种编译系统只接受属于自己的字段：ESP-IDF 写 `version` 和 `target`，PlatformIO 写
`environment`，Arduino 写 `profile`。

仅固件包模式请整个省略 `build` 对象。

#### 固件版本

| 字段 | 类型 | 必填 | 限制 | 填什么 |
|---|---|---|---|---|
| `flash.versions` | 数组 | 是 | 至少 1 项，最新版本在最前 | 每个已发布版本一项 |
| `flash.versions[].version` | 字符串 | 是 | 1–40 字符，不重复 | 展示给用户的版本号，例如 `1.0.0` |
| `flash.versions[].channel` | 字符串 | 是 | `experimental`、`beta`、`stable` | 该版本的成熟度 |
| `flash.versions[].sourceBuild` | 布尔 | 源码模式：最新版本填 `true` | — | 由 GitHub Actions 从 `source/` 编译这个版本 |
| `flash.versions[].manifestPath` | 字符串 | 仅固件包：每个版本必填 | `firmware/<version>/manifest.json` | 已提交的 manifest 路径 |
| `flash.versions[].manifestUrl`、`manifestSha256`、`releaseUrl` | 字符串 | 维护者使用 | — | 用于已经存放在 Registry GitHub Release 里的版本 |
| `flash.versions[].variants` | 数组 | 有[变体](#固件变体)的固件 | 1–12 项，每项为 `{ "id", "manifestPath" }` | 这个版本提供的每个变体各一个固件包 |
| `flash.variants` | 数组 | 有[变体](#固件变体)的固件 | 1–12 项，第一项为默认变体 | 用户可选择的变体，例如不同语言包 |
| `flash.variants[].id` | 字符串 | 是 | ≤ 40 字符，`^[a-z0-9]+(?:-[a-z0-9]+)*$`，不重复 | 固定的变体 ID，例如 `chinese` |
| `flash.variants[].label` | 字符串 | 是 | 1–40 字符 | 变体菜单里显示的名称，例如 `Chinese` |
| `flash.variants[].description` | 字符串 | 否 | 1–200 字符 | 显示在菜单下方的一句说明，例如包含哪些键盘布局 |
| `flash.notes` | 数组 | 否 | 1–12 项 | 烧录页上显示的安装提示；每项含 `title`（≤ 100）和 `description`（≤ 500） |

每个版本只能用一种交付方式：`sourceBuild: true`，或 `manifestPath`，或 Release 三元组，或 `variants`。

`author` 和 `origin` 用于网站署名展示；`source` 保存审核与固件打包使用的源码仓库、
许可证和本地编译路径。

`official` 和 `platform` 区域由 Seeed 或合作平台共同维护。合作伙伴条目使用
`"group": "partner"`、`"catalogSection": "platform"`、`"mode": "flash"` 或 `"mode": "external"`、
官方项目链接和官方标识。平台身份已经由条目名称和官方链接明确表达，因此作者署名
为可选项。普通外部 PR 统一进入 `community` 区域。维护者可以把历史迁移但资料尚未
齐全的条目标记为 `draft`；草稿不会出现在 Sticky Playground。

一句话总结：社区条目需要有明确源码地址，并通过源码或固件包形成可烧录版本。

## 两种贡献方式

### 源码模式

提交 `source/`，设置 `source.path`，加入配套的 `build` 配置，并把最新版本设置为
`"sourceBuild": true`。GitHub Actions 会在干净环境中编译源码，自动生成 manifest 和
全部 `.bin`。PR 阶段会生成临时构建产物供审核；PR 合并后会发布成固定版本的 GitHub
Release，供 Sticky 测试分支读取。
每个项目版本只对应一个固定 Release，因此源码更新时需要使用新的
`flash.versions[].version` 版本号。

### 仅固件包

填写 `source.url` 和 `source.license`，省略 `source.path` 与 `build`，并把完整固件放在
`firmware/<version>/`。manifest 必须记录每个 bin 的烧录地址、字节大小和 SHA-256。
项目 README 和 PR 需要记录实机型号、固件版本、固件来源和实机测试结果。

```json
"source": {
  "url": "https://github.com/example/my-firmware",
  "license": "MIT"
}
```

#### 仅固件包的 manifest.json

每个版本目录里有一个 `manifest.json` 和它列出的 `.bin` 文件。网站读取这份 manifest
在浏览器里烧录设备。

```json
{
  "name": "My Firmware",
  "version": "1.0.0",
  "flashSize": "16MB",
  "flashMode": "dio",
  "flashFreq": "80m",
  "baudRate": 460800,
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-S3",
      "parts": [
        { "path": "bootloader.bin",      "offset": 0,      "size": 21344,   "sha256": "<sha256>" },
        { "path": "partition-table.bin", "offset": 32768,  "size": 3072,    "sha256": "<sha256>" },
        { "path": "my-firmware.bin",     "offset": 65536,  "size": 1523712, "sha256": "<sha256>" }
      ]
    }
  ]
}
```

| 字段 | 必填 | 填什么 |
|---|---|---|
| `name` | 是 | 与 `firmware.json` 的 `name` 相同 |
| `version` | 是 | 与指向这份 manifest 的 `flash.versions[].version` 相同 |
| `flashSize` | 否 | 设备闪存大小，reTerminal Sticky 为 `16MB`；用来拒绝超出范围的分区 |
| `flashMode`、`flashFreq`、`baudRate`、`new_install_prompt_erase` | 否 | 传给浏览器烧录器；上面的值适用于 Sticky |
| `builds[].chipFamily` | 是 | `ESP32-S3` |
| `builds[].parts[].path` | 是 | 只写文件名，与 manifest 同目录，以 `.bin` 结尾 |
| `builds[].parts[].offset` | 是 | 烧录地址（十进制字节），来自编译产物的 `flasher_args.json` |
| `builds[].parts[].size` | 是 | 文件的精确字节数 |
| `builds[].parts[].sha256` | 是 | 文件的小写 SHA-256 |

各分区不能重叠，单个 `.bin` 不超过 32 MB。

**manifest 交给仓库自动生成。** 把 `.bin` 文件放进
`firmwares/my-firmware/firmware/1.0.0/`，在仓库根目录跑一条命令，它会自动算好每个文件的
大小和 SHA-256，并打印出可以直接粘进 `firmware.json` 的 `flash.versions` 条目：

```bash
npm run create:manifest -- my-firmware 1.0.0 --part bootloader.bin@0x0 --part partitions.bin@0x8000 --part firmware.bin@0x10000
```

如果是用 ESP-IDF 编译的，直接把命令指向编译产物，连地址都不用填：

```bash
npm run create:manifest -- my-firmware 1.0.0 --flasher-args source/build/flasher_args.json
```

只有一个合并镜像时，什么参数都不用加：

```bash
npm run create:manifest -- my-firmware 1.0.0
```

换了 `.bin` 之后再跑一次，大小和哈希会刷新，manifest 里原有的烧录参数会保留。

烧录地址来自 ESP-IDF 的 `build/flasher_args.json`（`flash_files`）或上游项目的发布说明。
单个合并镜像从地址 `0` 开始。想手动读这些数值可以用：

```bash
cd firmwares/my-firmware/firmware/1.0.0
wc -c *.bin                 # 大小
shasum -a 256 *.bin         # sha256（macOS/Linux）；Windows 用 certutil -hashfile 文件名 SHA256
```

一句话总结：提交源码时由 Action 产出固件；直接提交固件时由作者提供完整烧录包。

## Sticky 官方固件更新

由 Seeed 维护的 `sticky-factory` 更新使用仅固件包方式，并保持
`"group": "official"`、`"catalogSection": "official"` 和
`"mode": "flash"`。每个新官方版本存放在
`firmwares/sticky-factory/firmware/<version>/`，同时把
`flash.versions` 中的最新版本指向准确的本地路径
`firmware/<version>/manifest.json`。

版本目录保存经过测试的完整固件包。manifest 记录固件版本、芯片型号、烧录参数、
分区地址、字节大小、SHA-256，以及可选的 MD5。固件 README 和 PR 同步记录官方固件
产物来源及相同的包信息。

已经使用 Registry GitHub Release 的官方历史版本继续保留原有 `manifestUrl`、
`manifestSha256` 和 `releaseUrl`。这样，新版本使用仓库内存档，所有历史下载仍然保持
原来的固定地址。新官方版本提交后，其版本目录就是该版本唯一的交付记录。

提交时在 PR 模板中选择 **Official Sticky firmware update maintained by Seeed**，并完整
填写固件包来源和实机测试结果。

一句话总结：新官方固件进入版本目录，现有历史版本继续从原来的 Release 提供。

## 源码模式要求

源码模式的 `source/` 必须能够仅依靠本次提交的文件完成编译。它应包含工程构建
文件、应用代码、本地组件、依赖清单或锁定文件、默认配置和许可证。

Wi-Fi 密码、API Key、Token 和密码等用户私密信息使用占位符或首次运行配置方式。

自动编译流程支持 ESP-IDF、PlatformIO 和 Arduino 三种编译系统。选择项目本来就在用
的那一种，写进 `build.system`。PlatformIO 和 Arduino 的起步工程放在
[examples/](../examples/README.md)。

### ESP-IDF

```text
source/
  CMakeLists.txt
  sdkconfig.defaults
  main/
    CMakeLists.txt
    main.cpp
  components/
  LICENSE
```

```json
"build": {
  "system": "esp-idf",
  "version": "v5.4",
  "target": "esp32s3",
  "projectPath": "source"
}
```

`build.version` 决定 GitHub Actions 使用哪个 ESP-IDF 镜像版本，例如 `v5.0.5`、
`v5.3.2` 或 `latest`，流程不会统一锁定到某个固定版本。

### PlatformIO

```text
source/
  platformio.ini
  src/
    main.cpp
  LICENSE
```

```json
"build": {
  "system": "platformio",
  "environment": "sticky",
  "projectPath": "source"
}
```

`build.environment` 指定要编译哪个 `[env:...]` 段落，不带 `env:` 前缀。在
`platformio.ini` 里锁定平台版本，重新编译才能得到相同的二进制：

```ini
[env:sticky]
platform = espressif32@6.13.0
board = esp32-s3-devkitc-1
framework = arduino
```

### Arduino

Arduino CLI 要求 sketch 目录名与 `.ino` 文件名相同，因此工程目录用 sketch 的名字，
不要叫 `source`：

```text
my-sketch/
  my-sketch.ino
  sketch.yaml
  LICENSE
```

```json
"build": {
  "system": "arduino",
  "profile": "sticky",
  "projectPath": "my-sketch"
}
```

`build.profile` 指定 `sketch.yaml` 里的一个配置档。配置档会锁定开发板内核和每一个
库的版本，这是编译结果可复现的关键：

```yaml
profiles:
  sticky:
    fqbn: esp32:esp32:esp32s3
    platforms:
      - platform: esp32:esp32 (3.3.11)
        platform_index_url: https://espressif.github.io/arduino-esp32/package_esp32_index.json
default_profile: sticky
```

固件需要的开发板选项写进 `fqbn`，例如 reTerminal Sticky 的 32 MB Flash 与八线
PSRAM 对应 `esp32:esp32:esp32s3:PSRAM=opi,FlashSize=32M`。

使用其他编译系统的项目，先提交 Issue，让维护者先为该编译系统加入可重复执行的 CI
构建适配，再提交正式固件 PR。

一句话总结：源码必须让审核机器能够从零重新编译，而不是只留一个外部链接。

## 可选的本地编译

作者可以在提交 PR 前先做一次本地编译。按声明的编译系统，在工程目录里执行对应命令：

```bash
# ESP-IDF
idf.py set-target esp32s3
idf.py -D PROJECT_VER=1.0.0 build

# PlatformIO
pio run -e sticky

# Arduino
arduino-cli compile --profile sticky
```

这一步用于作者在提交前确认工程能正常编译。Registry 会忽略本地生成的编译产物、
配置文件、依赖缓存和编辑器配置。PR 提交后，正式固件由 GitHub Actions 重新编译
并整理，无需把本机生成的文件放进 PR。

一句话总结：本地编译是可选自测，正式固件统一由 Action 生成。

## 本地自动检查

安装 Node.js 20 或更高版本，然后执行：

```bash
npm test
npm run validate
```

自动检查会确认：

- 目录名与项目 ID 一致；
- 必填资料和 HTTPS 链接完整；
- 项目 README 和声明的源码许可证存在；
- 设置 `source.path` 时，本地源码目录和该编译系统的工程文件存在；
- 图片格式正确，SVG 只包含静态内容；
- manifest 结构正确；
- 每个已提交固件文件存在，大小和 SHA-256 一致；
- 不同固件分区的烧录地址没有重叠；
- 社区条目满足所选交付路径的要求：完整刷写包或外链申请资料。
- Sticky 最新官方固件使用仓库内的标准版本目录。

一句话总结：这一步负责提前发现“少文件、固件不匹配、烧录地址错误”等问题。

源码模式的 manifest 和固件文件检查会在 Action 编译后执行；仅固件包模式直接检查
PR 中提交的文件。

### 常见校验报错

| 报错文字 | 原因 | 修法 |
|---|---|---|
| `integrations: entries belong in firmwares/ with their metadata in firmware.json` | 分支基于早前的目录结构 | 先与上游 `main` 同步，再把条目移到 `firmwares/<id>/`，并把元数据文件改名为 `firmware.json` |
| `firmwares/my-firmware: is missing firmware.json` | 文件没创建或名字不对 | 创建 `firmwares/my-firmware/firmware.json` |
| `...firmware.json: contains unsupported field "..."` | 出现了字段说明里没有的键 | 删掉或修正拼写 |
| `...firmware.json.id: must match the directory name "..."` | `id` 与目录名不一致 | 改成一样 |
| `...firmware.json.category: is required for community firmware entries` | 缺 `category` | 从十一个值里选一个 |
| `...firmware.json.author: is required for community firmware` | 缺 `author` | 补上 `author.name` |
| `...firmware.json.source.license: is required for firmware-only packages` | 仅固件包没写许可证 | 补上 `source.license` |
| `...firmware.json.build: is required when source.path is provided` | 源码模式缺 `build` | 补上 `build` 对象 |
| `...firmware.json.build.projectPath: must contain CMakeLists.txt for the esp-idf build system` | `projectPath` 为空或指错目录 | 把工程根目录提交到该路径。PlatformIO 需要 `platformio.ini`，Arduino 需要 `sketch.yaml` |
| `...firmware.json.build: contains unsupported field "target"` | 混用了其他编译系统的字段 | 只保留当前 `build.system` 接受的字段 |
| `...flash.versions[0].sourceBuild: must be true for a source contribution` | 最新版本没有 `sourceBuild` | 第一项加上 `"sourceBuild": true` |
| `...flash.versions[0]: must use exactly one firmware delivery method` | `sourceBuild` 和 `manifestPath` 同时出现，或都没有 | 只保留一种 |
| `...manifestPath: must be inside the firmware/ directory` | manifest 放错位置 | 移到 `firmware/<version>/manifest.json` |
| `...manifestPath: version must match firmware version "1.0.0"` | manifest 的 `version` 与 `flash.versions[].version` 不一致 | 改成一样 |
| `...variants[0].id: "chinese" is not declared in flash.variants` | 版本里列出的变体没有在 `flash.variants` 中声明 | 在 `flash.variants` 中加上这个变体 |
| `...flash.variants[1].id: "korean" is not offered by any firmware version` | 声明的变体还没有任何固件包 | 在某个版本下加入它的固件包，或删除这条声明 |
| `...parts[0].path: must be one .bin filename beside the manifest` | 路径带目录或后缀不对 | 文件放在 manifest 旁边，只写文件名 |
| `...parts[0].size: expected 1523712 bytes but found 1523700` | `size` 写错 | 重新 `wc -c` 后更新 |
| `...parts[0].sha256: does not match the firmware file` | 哈希写错，或算完哈希后文件又变了 | 重新 `shasum -a 256` 后更新 |
| `...parts[1]: overlaps the previous firmware part` | 某个分区的 `offset + size` 压到了下一个分区 | 对照 `flasher_args.json` 检查地址 |
| `...assets.preview: does not contain a valid PNG file signature` | JPG 改名成了 `.png`（或类似情况） | 使用真实后缀 |
| `...source.LICENSE: references a missing file: source/LICENSE` | 源码目录缺许可证文件 | 加上 `source/LICENSE` |

## 提交 pull request

[CONTRIBUTING.zh-CN.md → 三种提交方式](../CONTRIBUTING.zh-CN.md#5-三种提交方式)
里的任一方式都可以；固件文件较多，用 git 最方便。

```bash
git checkout -b add-my-firmware
git add firmwares/my-firmware
git commit -m "feat: add My Firmware 1.0.0"
git push -u origin add-my-firmware
```

然后向 `Seeed-Projects/reterminal-sticky-playground-registry` 的 `main` 发起 pull
request，并填写模板：

1. **Contribution type** 勾选一条 **Firmware:** 开头的类型。
2. 完成 **Common verification**。
3. 在 **Firmware** 一节填写名称、目录、版本、上游项目、许可证，仅固件包还要填产物来源和 SHA-256。
4. 勾选 **Package type**，只完成对应的子清单（源码模式或仅固件包）。
5. 完成 **Physical-device test**：设备版本、安装方式、版本号、测试过的主流程、重启/USB 结果。

标题建议：`Add <Firmware Name> <version>`。

源码模式：PR 打开后 GitHub Actions 会编译项目。**Build <id>** 任务完成后，其页面上有
名为 `firmware-<id>-<version>` 的产物，里面是 `manifest.json` 和 `.bin` 文件。你可以
下载后用 `esptool` 或浏览器烧录器烧录，用审核者将要发布的同一份字节完成真机测试。

一句话总结：推分支、开 PR、按模板填固件信息和真机测试记录。

## 真实设备测试

按照 `manifest.json` 中相同的地址，把固件烧录到一台 reTerminal Sticky。至少验证：

- 上电和第一次启动；
- 项目的主要使用流程；
- 项目使用到的触摸和硬件按键；
- 使用存储功能时的重启和数据恢复；
- USB 重新连接后再次完整安装。

在 PR 中记录测试硬件、ESP-IDF 版本、固件版本和结果。建议附上主流程的照片或短视频，
方便审核者核对预览图和实际行为。

一句话总结：能编译只是第一关，真实 Sticky 能正常运行才具备发布条件。

## PR 审核和自动编译

PR 需要包含所选贡献方式对应的内容、项目资料、图片和实机测试结果。
GitHub Actions 会依次执行：

1. 检查 Registry 结构和仅固件包模式提交的文件。
2. 按每个源码项目声明的工具链版本进行编译。
3. 根据工具链给出的烧录表自动生成 manifest 和完整固件包。
4. 把生成的固件作为 PR 临时构建产物，供维护者下载审核。

审核卡片还会列出对官方固件或 Partner Firmwares 的改动。这两栏由 Seeed 或合作平台维护，社区投稿请放到 Community Firmwares。

当这些检查通过，并且维护者确认项目用途、许可证、兼容性和实机结果后，PR 才进入合并。

一句话总结：作者提交源码，自动流程负责生成可审核的固件成品。

## 合并后如何进入 Sticky 官网

Registry PR 合并后不会立刻进入正式生产站。维护者按照下面的顺序发布：

1. 合并资料完整且检查通过的 Registry PR。
2. 等待 Registry `main` 的 Action 发布源码编译固件 Release。
3. 在 Sticky 固定测试分支更新所锁定的 Registry 提交。
4. 本地构建 Sticky，确认新卡片和烧录页面正确生成。
5. 从本地 Sticky 页面把固件烧录到真实设备并验收。
6. 把测试通过的 Sticky 分支合并到 Sticky `main`。
7. 由公司服务器构建网站，并通过 Kubernetes 发布。

这条流程把“外部贡献审核”“实机验收”和“正式上线”分成三个明确阶段，同时保持
Sticky 网站仓库闭源。

一句话总结：合并公开 PR 是进入测试，Sticky 实机验收通过后才进入官网。

## 更新已有固件

发布新版本时：

1. 在 `flash.versions` 最前面加入新版本。
2. 源码模式更新 `source/`，并把新版本设置为 `sourceBuild: true`。
3. 仅固件包模式把经过测试的固件包放入 `firmware/<version>/`。
4. 保留仍被 `firmware.json` 引用的旧版本目录。
5. 重新运行自动检查和真实设备测试。
6. 在 PR 中说明用户能看到的变化和升级后的行为。

一句话总结：每个版本保留测试结果；源码模式的历史固件保存在对应 GitHub Release。

## 固件变体

同一个版本需要发布多个固件镜像时（例如每种语言包一个镜像），使用变体。这个固件在
Playground 上仍然只有一张卡片；烧录页左边是变体菜单，右边是版本菜单，版本菜单列出所选
变体的全部版本。

变体适用于社区固件和合作伙伴固件的仅固件包。在 `flash.variants` 中声明每个变体，再在
提供该变体的版本下列出它的固件包：

```json
"flash": {
  "variants": [
    { "id": "default", "label": "Default", "description": "US, UA, DE, FR, and HE keyboard layouts" },
    { "id": "chinese", "label": "Chinese", "description": "US and Simplified Chinese input" }
  ],
  "versions": [
    {
      "version": "1.0.28",
      "channel": "stable",
      "variants": [
        { "id": "default", "manifestPath": "firmware/1.0.28/default/manifest.json" },
        { "id": "chinese", "manifestPath": "firmware/1.0.28/chinese/manifest.json" }
      ]
    },
    { "version": "1.0.25", "channel": "stable", "manifestPath": "firmware/1.0.25/manifest.json" }
  ]
}
```

- `flash.variants` 的第一项是默认变体。烧录页默认选中它，只写 `manifestPath` 的版本也
  归属于它，所以已上线的单包版本保持原样即可。
- 每个变体的固件包放在 `firmware/<version>/<variant>/`，包含自己的 `manifest.json` 和
  `.bin` 文件；manifest 的 `version` 与所属版本一致。
- 一个版本可以只提供部分变体；每个声明的变体至少由一个版本提供，且社区固件的最新版本包含默认首变体，确保烧录页默认打开最新版本。

用 `--variant` 生成变体的 manifest，命令会打印出要粘贴到该版本 `variants` 列表中的条目：

```bash
npm run create:manifest -- draftling 1.0.28 --variant chinese
```

官网表单一次整理上述结构中的一份固件包。在
[Firmware 页面](https://www.seeedstudio.com/sticky/playground/firmware/)选择 **已有固件**，
选中已发布的卡片，再提交变体名称、版本和固件包。表单没有列出的固件继续使用这里的手动结构，
官方固件和从源码构建的固件都属于这一类。

一句话总结：一张卡片对应一个固件；变体在每个版本下分别存放，烧录页用两个菜单组合选择。

## PR 提交前清单

- [ ] 一个项目目录包含本次完整贡献。
- [ ] `firmware.json` 使用所选贡献类型规定的分组、目录区域和模式。
- [ ] 社区固件条目已填写文档列出的 `category`。
- [ ] 已选择“源码 + 构建配置”或“仅固件包 + 对应贡献类型要求的产物来源信息”。
- [ ] 官方固件更新使用仓库内版本目录，并记录官方固件产物来源。
- [ ] 源码模式使用 `sourceBuild: true`，或仅固件包模式包含 manifest 和全部必需 `.bin`。
- [ ] README 和 PR 写明经过测试的固件来源和固件版本。
- [ ] `npm test` 和 `npm run validate` 全部通过。
- [ ] 这套固件已在真实 reTerminal Sticky 上完成测试。
- [ ] PR 写明测试硬件、固件版本、测试结果，以及适用时的编译版本。

合作伙伴外链条目需填写 `external.submission`，说明交付原因、完整流程和使用条件；使用上游 `source.url`，不包含 `source.path`、`build` 或烧录包。网站发布前需审核外部目标。
