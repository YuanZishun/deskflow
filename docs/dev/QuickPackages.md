# DeskLink 1.27.2 安装指南

DeskLink 是基于 Deskflow 的第三方换壳版（非官方），默认使用 Qt Quick 界面，保留经典界面回退入口。

**[下载最新正式版](https://github.com/YuanZishun/deskflow/releases/latest)** · [固定下载 1.27.2](https://github.com/YuanZishun/deskflow/releases/tag/desklink-v1.27.2)

在两台电脑上分别选择与系统和处理器匹配的安装包。首次使用建议两端都安装同一版本。下表对应标签 `desklink-v1.27.2`。

| 系统 | 处理器 | Releases → Assets 中的安装包 |
| --- | --- | --- |
| macOS 15 或更高版本 | Apple Silicon | `DeskLink-1.27.2-macOS-arm64.dmg` |
| Fedora 44 / 45 | Intel / AMD，x86_64 | `DeskLink-1.27.2-Linux-x86_64.rpm` |
| Fedora 44 / 45 | ARM64，aarch64 | `DeskLink-1.27.2-Linux-aarch64.rpm` |

**Fedora 44 和 45 共用同一架构的 RPM。** 文件名中的 Linux 仅标识包类型，本版支持范围为表中的 Fedora 版本与架构。

GitHub 另行生成 **Source code (zip)** 和 **Source code (tar.gz)** 两份源码归档。直接安装时请选上表中的文件。每个安装包都带界面和键鼠核心。GitHub 在附件旁提供 SHA-256 摘要，发布页不另附校验文件。安装前将本地计算结果与对应附件的 `sha256:` 后 64 位字符逐一比对，不一致时停止安装。

## macOS

1. 在苹果菜单的「关于本机」确认芯片与系统版本。退出正在运行的 Deskflow 或 DeskLink，下载表中的 DMG。在终端进入下载目录，执行 `shasum -a 256 DeskLink-1.27.2-macOS-arm64.dmg`，核对摘要。
2. 双击 DMG，将 **DeskLink.app** 拖入 **Applications（应用程序）**。等复制完成后在访达中推出磁盘映像，再从「应用程序」打开 DeskLink。不要从挂载的镜像直接启动。安装包使用本机临时签名，未经 Apple 公证。若系统安全策略拦截，请保留提示并停止安装，无需关闭系统保护。
3. 在「连接诊断」点击「检查辅助功能授权」，按提示到系统设置的「隐私与安全性」为当前 DeskLink 授权。系统请求本地网络或输入监控权限时，确认应用来源和用途后再授权。按系统提示重新打开应用，回到「连接诊断」点击「重新检测」。
4. 安装到「应用程序」后，默认配置目录为 `~/Library/Application Support/Deskflow Quick`。早期测试包旁的 `TestProfile` 请在本机保留备份。若新安装没有旧配对记录，请重新配对。两台电脑各自生成证书，切勿相互复制配置或私钥。

同包的经典界面与新版共用配置，与日用 Deskflow 配置隔离。如需使用经典界面，先退出应用，再执行 `/Applications/DeskLink.app/Contents/MacOS/Deskflow --widgets`。内部可执行文件名仍为 `Deskflow`，原有 `--quick` 参数继续可用。

## Fedora

1. 在终端分别执行 `rpm -E %fedora` 和 `uname -m`，确认系统为 Fedora 44 或 45，再按处理器架构下载一个 RPM。退出正在运行的 Deskflow 或 DeskLink。
2. 进入下载目录，执行以下命令并核对 GitHub 上的 SHA-256。请在同一终端继续后面的步骤。

   ```bash
   pkg="./DeskLink-1.27.2-Linux-$(uname -m).rpm"
   sha256sum "$pkg"
   ```

3. 首次安装执行 `sudo dnf install "$pkg"`，升级执行 `sudo dnf upgrade "$pkg"`。确认 dnf 提示的目标包和依赖。Fedora 45 上显示 `fc44` 构建标记是正常的。首次安装需要能访问 Fedora 软件源。这些 RPM 未使用 Fedora 发行版签名。
4. 在图形桌面的应用菜单打开 **DeskLink**，或以普通用户运行 `deskflow-quick`。Wayland 会话中，按系统门户提示授权输入捕获或远程桌面。若没有出现授权窗口，请先确认桌面环境支持相应的门户。
5. 若要回退到经典界面，先退出应用，再运行 `deskflow-quick --widgets`。内部 RPM 包名和启动命令保留 `deskflow-quick`，可用 `rpm -q deskflow-quick` 确认安装版本。卸载命令为 `sudo dnf remove deskflow-quick`。两个入口的配置、状态与缓存共用各自 XDG 目录下的 `deskflow-quick` 子目录。

## 1.27.2 连接与诊断

两端都升级后，可在任一台电脑的「发现设备」里选择对方，输入对方当前的六位设备码。两端均需开启「允许被发现」。若直连在收到对方数据前遭到拒绝或超时，应用会尝试通过最近的同网段发现消息邀请对方回连。回连不等同于信任，首次配对仍需设备码，之后仍需校验证书。

已配对桌面客户端优先连接原键鼠端口。双方都支持备用通道、启用 TLS 和对端验证且服务端使用兼容的内置配置时，直连失败后可以使用经双方认证的备用连接。若两端均无法接收入站，或无线网络将设备完全隔离，需改用允许设备互访的局域网。应用不连接云中继，不修改防火墙。

「连接诊断」提供防火墙和键盘状态。启动、网络变化、切回应用和点击「重新检测」会刷新检查。Mac 检查应用防火墙，Fedora 查询当前主网卡所在 firewalld 区域的常规规则。自定义策略、其他安全软件和对端防火墙可能改变实际结果，提醒本身不表示连接已失败。

鼠标已跨屏但无法输入时，在两端打开「连接诊断 → 调试日志」（Mac 用 ⌘⇧L，其他平台用 Ctrl+Shift+L），检查提供键鼠一端的监听权限、受控端的虚拟键盘与布局状态。日志仅在内存保留最近 300 条脱敏摘要，可筛选或复制。复制内容可能随剪贴板同步，请先复核。请勿发送设备码、证书或输入内容。

## 第一次连接

下面以 Mac 提供键鼠、Fedora 接受控制为例。两端接入同一可信局域网，确认设备名称不同，并在「偏好设置」中开启「允许被发现」。

1. **只在 Mac 上点击「共享本机键鼠」。** 进入监听状态后，在 Fedora 的「发现设备」中找到 Mac。
2. 在 Fedora 点击「配对」，输入 Mac 首页当前的六位设备码。输满自动校验，Mac 端无需输入或比对。已配对时，直接从 Fedora 的「我的设备」选择 Mac，点击「连接」。
3. 在 Fedora 的键鼠选择页选 **Mac 的设备名**，点击「确认连接」。如果 Fedora 也在空闲监听，先点「停止本机监听」，等停止后再确认连接。两端都显示「已连接」后，在 Mac 调整「屏幕排列」。
4. 发现不到对方时，检查双方是否在同一网段，以及 Bonjour、Avahi 和局域网组播是否可用。也可在 Fedora 选择「手动连接」，输入 Mac 首页显示的局域网 IPv4 地址或主机名，点击「设备码配对」。详见[双机验收与故障排查](QtQuick-Two-Macs.md)。

## 本地构建

使用对应标签的干净源码目录。Fedora 发布构建需要 Docker 或 Podman。每个架构仅在 Fedora 44 中编译一次。以下示例构建 x86_64，ARM64 对应 `ARCH=aarch64`。

```bash
export DESKLINK_RELEASE_VERSION=1.27.2
ARCH=x86_64
bash deploy/linux/build-quick-rpm.sh container 44 "$ARCH"
```

对同一架构的同一份 RPM，分别在 Fedora 44 和 45 的干净容器中用 dnf 安装并离屏启动验证。内部产物路径是 `dist/fedora-44-$ARCH/deskflow-quick-*.fc44.$ARCH.rpm`。发布器按上表重命名，保留 RPM 内部的 `deskflow-quick` 包名和 `fc44` 构建标记。可用 `DESKFLOW_MBEDTLS_ARCHIVE` 指定由构建脚本校验摘要的官方源码包。

Apple Silicon Mac 需要 Python 3.11 或更高版本、Xcode 或命令行工具、Qt 6.10.3 桌面 SDK、Qt Shader Tools、OpenSSL 3 静态库、Ninja 和 CMake 3.31。在仓库根目录执行以下命令。按实际安装位置调整 Qt 路径。

```bash
tools="$(mktemp -d /private/tmp/desklink-dmg-tools.XXXXXXXX)"
python3 -m venv "$tools"
source "$tools/bin/activate"
python3 -m pip install --require-hashes -r deploy/mac/requirements-dmg.txt
export DESKLINK_RELEASE_VERSION=1.27.2
QT_ROOT_DIR="$HOME/Qt/6.10.3/macos" OPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" \
  zsh deploy/mac/build-quick-test.zsh dist
```

脚本在内置盘独立构建，输出 `dist/DeskLink-macOS-arm64.dmg`，执行离屏回归、签名和 QML 启动检查。默认不向桌面注入按键。安装包冒烟测试无法覆盖真实网络、系统授权和跨机键鼠输入。

## 正式版发布维护

日常提交只运行 CI，不公开发布安装包。正式版入口为 [Releases/latest](https://github.com/YuanZishun/deskflow/releases/latest)。[1.27.0](https://github.com/YuanZishun/deskflow/releases/tag/desklink-v1.27.0) 保留原有 ZIP 和分系统版本的 RPM，早期 [quick-preview](https://github.com/YuanZishun/deskflow/releases/tag/quick-preview) 已冻结保留。

1. 核对发布提交与 CI 结果。构建使用 `DESKLINK_RELEASE_VERSION=X.Y.Z`，标签使用 `desklink-vX.Y.Z`。本版对应 `DESKLINK_RELEASE_VERSION=1.27.2` 和 `desklink-v1.27.2`。
2. 由有发布权限的维护者创建指向目标提交的标签。经批准后只推送本次标签，例如 `git push origin refs/tags/desklink-v1.27.2`。不要批量推送、移动或覆盖已发布的标签。
3. 核对三份安装包都来自同一标签。每份 RPM 均需通过 Fedora 44 和 45 的安装与离屏启动验证。macOS 需检查 DMG、应用签名和启动。仅上传上表中的三个安装包，GitHub 自动提供两份源码归档和安装包摘要。
4. **macOS runner 不可用时**，确认 Fedora 已为同一标签创建发布草稿，两份 RPM 已上传且通过验证。在 Apple Silicon Mac 上从该标签的干净检出设置发布版本变量，运行上面的 macOS 构建脚本。检查生成的 DMG，确认其中的应用不含 `TestProfile`、配置、私钥、信任库或本机缓存。将应用复制到内置盘，推出镜像后验证启动。
5. 将验证过的原始 DMG 按表中正式文件名上传到已有草稿，核对 GitHub 的 SHA-256 与本地结果一致。确认三个安装包齐全，再将草稿发布为正式版，确保未勾选预发布，并检查 `Releases/latest` 指向该版本。
