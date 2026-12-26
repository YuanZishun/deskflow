# DeskLink 1.27.0 安装指南

DeskLink 是基于 Deskflow 的第三方换壳版（非官方），默认使用 Qt Quick 界面，保留经典界面回退入口。

**[下载最新正式版](https://github.com/YuanZishun/deskflow/releases/latest)** · [固定下载 1.27.0](https://github.com/YuanZishun/deskflow/releases/tag/desklink-v1.27.0)

在两台电脑上分别选择与系统和处理器匹配的安装包。首次使用建议两端都安装同一版本。下表对应标签 `desklink-v1.27.0`。

| 系统 | 处理器 | Releases → Assets 中的安装包 |
| --- | --- | --- |
| macOS 15 或更高版本 | Apple Silicon | `DeskLink-1.27.0-macOS-arm64.zip` |
| Fedora 44 | Intel / AMD，x86_64 | `DeskLink-1.27.0-fc44-x86_64.rpm` |
| Fedora 45 | Intel / AMD，x86_64 | `DeskLink-1.27.0-fc45-x86_64.rpm` |
| Fedora 45 | ARM64，aarch64 | `DeskLink-1.27.0-fc45-aarch64.rpm` |

GitHub 另行生成 **Source code (zip)** 和 **Source code (tar.gz)** 两份源码归档。直接安装时请选上表中的文件。每个安装包都带界面和键鼠核心。GitHub 在附件旁提供 SHA-256 摘要，发布页不另附校验文件。安装前将本地计算结果与对应附件的 `sha256:` 后 64 位字符逐一比对，不一致时停止安装。

## macOS

1. 在苹果菜单的「关于本机」确认芯片与系统版本。退出正在运行的 Deskflow 或 DeskLink，下载表中的 ZIP。在终端进入下载目录，执行 `shasum -a 256 DeskLink-1.27.0-macOS-arm64.zip`，核对摘要。
2. 将 ZIP 解压到内置磁盘，双击 **DeskLink/DeskLink.app**。安装包使用本机临时签名，未经 Apple 公证。若系统安全策略拦截，请保留提示并停止安装，无需关闭系统保护。
3. 在「连接诊断」点击「检查辅助功能授权」，按提示到系统设置的「隐私与安全性」为当前 DeskLink 授权。系统请求本地网络或输入监控权限时，确认应用来源和用途后再授权。按系统提示重新打开应用，回到「连接诊断」点击「重新检测」。
4. 首次安装默认使用 `~/Library/Application Support/Deskflow Quick`。从旧测试包升级时，请保留原 `Deskflow-Quick` 或 `DeskLink` 文件夹中与应用同级的 `TestProfile`。两台电脑各自生成证书，切勿相互复制配置或私钥。

同包的经典界面与新版共用配置，与日用 Deskflow 配置隔离。如需使用经典界面，先退出应用，再从包含 `DeskLink.app` 的目录执行 `./DeskLink.app/Contents/MacOS/Deskflow --widgets`。内部可执行文件名仍为 `Deskflow`，原有 `--quick` 参数继续可用。

## Fedora

1. 在终端分别执行 `rpm -E %fedora` 和 `uname -m`，按上表下载对应的一个 RPM。系统版本和架构都要匹配。退出正在运行的 Deskflow 或 DeskLink。
2. 进入下载目录，执行以下命令并核对 GitHub 上的 SHA-256。请在同一终端继续后面的步骤。

   ```bash
   pkg="./DeskLink-1.27.0-fc$(rpm -E %fedora)-$(uname -m).rpm"
   sha256sum "$pkg"
   ```

3. 首次安装执行 `sudo dnf install "$pkg"`，升级执行 `sudo dnf upgrade "$pkg"`。确认 dnf 提示的目标包和依赖。首次安装需要能访问 Fedora 软件源。这些 RPM 未使用 Fedora 发行版签名。
4. 在图形桌面的应用菜单打开 **DeskLink**，或以普通用户运行 `deskflow-quick`。Wayland 会话中，按系统门户提示授权输入捕获或远程桌面。若没有出现授权窗口，请先确认桌面环境支持相应的门户。
5. 若要回退到经典界面，先退出应用，再运行 `deskflow-quick --widgets`。内部 RPM 包名和启动命令保留 `deskflow-quick`，可用 `rpm -q deskflow-quick` 确认安装版本。卸载命令为 `sudo dnf remove deskflow-quick`。两个入口的配置、状态与缓存共用各自 XDG 目录下的 `deskflow-quick` 子目录。

## 第一次连接

下面以 Mac 提供键鼠、Fedora 接受控制为例。两端接入同一可信局域网，确认设备名称不同，并在「偏好设置」中开启「允许被发现」。

1. **只在 Mac 上点击「共享本机键鼠」。** 进入监听状态后，在 Fedora 的「发现设备」中找到 Mac。
2. 在 Fedora 点击「配对」，输入 Mac 首页当前的六位设备码。输满自动校验，Mac 端无需输入或比对。已配对时，直接从 Fedora 的「我的设备」选择 Mac，点击「连接」。
3. 在 Fedora 的键鼠选择页选 **Mac 的设备名**，点击「确认连接」。如果 Fedora 也在空闲监听，先点「停止本机监听」，等停止后再确认连接。两端都显示「已连接」后，在 Mac 调整「屏幕排列」。
4. 发现不到对方时，检查双方是否在同一网段，以及 Bonjour、Avahi 和局域网组播是否可用。也可在 Fedora 选择「手动连接」，输入 Mac 首页显示的局域网 IPv4 地址或主机名，点击「设备码配对」。详见[双机验收与故障排查](QtQuick-Two-Macs.md)。

## 本地构建

使用对应版本的干净源码目录。Fedora 44 或 45 本机先执行 `sudo bash deploy/linux/build-quick-rpm.sh deps`，再以普通用户执行 `bash deploy/linux/build-quick-rpm.sh all`。也可在安装 Docker 或 Podman 的构建机运行 `bash deploy/linux/build-quick-rpm.sh container 45 x86_64`，按上表替换系统版本及架构。容器构建只复制 Git 跟踪的输入，并在同版本干净容器内安装和检查 RPM。可用 `DESKFLOW_MBEDTLS_ARCHIVE` 指定由构建脚本校验摘要的官方源码包。

Apple Silicon Mac 需要 Xcode 或命令行工具、Qt 6.10.3 桌面 SDK、Qt Shader Tools、OpenSSL 3 静态库、Ninja 和 CMake 3.31。在仓库根目录执行以下命令。按实际安装位置调整 Qt 路径。

```bash
QT_ROOT_DIR="$HOME/Qt/6.10.3/macos" OPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" \
  zsh deploy/mac/build-quick-test.zsh dist
```

脚本在内置盘独立构建，执行离屏回归、打包、重新解压、签名和 QML 启动检查。默认不向桌面注入按键。安装包冒烟测试无法覆盖真实网络、系统授权和跨机键鼠输入。

## 正式版发布维护

日常提交只运行 CI，不发布安装包。旧版 [quick-preview](https://github.com/YuanZishun/deskflow/releases/tag/quick-preview) 已冻结并保留，供历史版本追溯。正式版入口是 [Releases/latest](https://github.com/YuanZishun/deskflow/releases/latest)。

1. 确认待发布提交、CI 结果和版本号。构建使用 `DESKLINK_RELEASE_VERSION=X.Y.Z`，标签使用 `desklink-vX.Y.Z`。例如 1.27.0 对应 `DESKLINK_RELEASE_VERSION=1.27.0` 与 `desklink-v1.27.0`。
2. 由有发布权限的维护者核对并创建指向该提交的标签。经批准后仅推送本次标签，例如 `git push origin refs/tags/desklink-v1.27.0`。不要批量推送、移动或覆盖已发布的标签。
3. 核对正式版的四个安装包都来自同一标签，版本与架构符合上表，签名、安装及冒烟检查通过。仅上传四个安装包，GitHub 自动提供两份源码归档和安装包摘要。
4. **macOS runner 不可用时**，先确认 Fedora 已为该标签创建发布草稿，三个 RPM 均已上传并通过验证。在 Apple Silicon Mac 上从同一标签的干净检出设置对应版本变量，使用上面的 macOS 脚本输出到新目录。仅采用脚本验证过的原始 ZIP，确认解压后能直接打开 `DeskLink.app`，不含 `TestProfile`、配置、私钥、信任库或本机缓存。不要重新压缩已运行过的目录。
5. 将补建的 ZIP 按正式文件名上传至该标签已有的草稿，核对 GitHub 的 SHA-256 与本地结果一致。确认四个安装包齐全，再将草稿发布为正式版，确保未勾选预发布，并检查 `Releases/latest` 指向该版本。
