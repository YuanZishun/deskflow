# DeskLink 跨平台预览包

DeskLink 是 **Deskflow 的非官方换壳版**，使用 Qt Quick 界面，保留经典界面回退入口。

**[下载 DeskLink 滚动预览版](https://github.com/YuanZishun/deskflow/releases/tag/quick-preview)**。在发布说明的表格里找到自己的系统，下载同一行的安装包和 `.sha256` 校验文件。各平台独立更新，验证尚未完成时会保留上一次成功的包。两台电脑联调前，请对照表中的提交和构建记录，优先选同一提交。

| 目标 | Release 文件名特征 | 启动方式 |
| --- | --- | --- |
| macOS 15+，Apple Silicon | `DeskLink-macOS-arm64-….zip` | 内置盘解压，双击 `DeskLink/DeskLink.app` |
| Fedora 44，Intel / AMD | `deskflow-quick-….fc44.x86_64.rpm` | 用 dnf 安装，从应用菜单打开 DeskLink |
| Fedora 45，Intel / AMD | `deskflow-quick-….fc45.x86_64.rpm` | 用 dnf 安装，从应用菜单打开 DeskLink |
| Fedora 45，ARM64 | `deskflow-quick-….fc45.aarch64.rpm` | 用 dnf 安装，从应用菜单打开 DeskLink |

每个 RPM 都包含完整界面和键鼠核心。Fedora 44 与 45 的构建分别依赖 Qt 6.11 / OpenSSL 3 和 Qt 6.12 / OpenSSL 4，x86_64 与 aarch64 也使用不同的机器指令，因此分成三个包。请只安装匹配系统和架构的一个包。

[GitHub Actions](https://github.com/YuanZishun/deskflow/actions) 中的 **DeskLink preview packages** 在 `feat/qt-quick-ui` 分支推送后自动构建和测试。macOS 的原始构建产物名为 `DeskLink-macOS-arm64.zip`。发布到上面的固定预览页时，文件名会加上提交、运行和摘要等版本信息。请从表格下载，避免误选历史附件。

## macOS 启动与升级

1. 退出同机正在运行的 Deskflow 或 DeskLink。在下载目录执行 `shasum -a 256 -c 实际文件名.zip.sha256`，将文件名替换为下载的校验文件名。结果应为 `OK`。
2. 解压到内置磁盘，双击 **DeskLink/DeskLink.app**。应用使用本地临时签名，未经 Apple 公证。若被安全策略拦截，请保留提示，不要关闭系统保护。
3. 新安装继续使用 `~/Library/Application Support/Deskflow Quick`。使用旧版同目录配置时，把新 `DeskLink.app` 放到原来的 `Deskflow-Quick` 或 `DeskLink` 文件夹中，保留本机原有的 `TestProfile`。不要把配置目录复制到另一台电脑，其中包含私钥和信任记录。

经典界面与新版共用测试配置，和日用 Deskflow 配置隔离。先退出应用，再从包含 `DeskLink.app` 的目录执行 `./DeskLink.app/Contents/MacOS/Deskflow --widgets`。内部可执行名仍是 `Deskflow`，原有 `--quick` 参数继续可用。

## Fedora 安装与升级

执行 `rpm -E %fedora` 和 `uname -m` 确认版本与架构。将下载的一个 RPM 和对应校验文件放在同一空目录，退出同机正在运行的 Deskflow 或 DeskLink。进入该目录后执行以下命令。首次安装需要能连接 Fedora 软件源。

```bash
sha256sum -c ./deskflow-quick-*.fc$(rpm -E %fedora).$(uname -m).rpm.sha256 &&
  sudo dnf install ./deskflow-quick-*.fc$(rpm -E %fedora).$(uname -m).rpm
```

安装后从桌面菜单启动 **DeskLink**，或在图形会话中以普通用户运行 `deskflow-quick`。Wayland 下按系统提示授权输入捕获或远程桌面。首次连接前，确认所用桌面环境支持对应的系统门户。

为兼容旧版更新，RPM 包名和命令仍是 `deskflow-quick`。升级前先校验新包，再用 `sudo dnf upgrade ./实际文件名.rpm`。经典界面入口为 `deskflow-quick --widgets`，卸载命令为 `sudo dnf remove deskflow-quick`。配置、状态和缓存分别保存在对应 XDG 目录的 `deskflow-quick` 子目录。

## 用 Mac 的键鼠控制 Fedora

1. 两端接入同一可信局域网，在「偏好设置」打开「允许被发现」。**只在 Mac 上点「共享本机键鼠」**，Fedora 负责发起连接。
2. 首次配对时，Fedora 在「发现设备」中选 Mac，点击「配对」，输入 Mac 页面上的六位设备码。输满后自动校验，Mac 端无需输入或比对。以后从「我的设备」找到 Mac，点「连接」即可。
3. 在 Fedora 的键鼠选择页选 **Mac 的设备名**，点「确认连接」。如果 Fedora 也在空闲监听，先点「停止本机监听」，等停止后再次确认所选为 Mac，再点「确认连接」。双方显示「已连接」后，在 Mac 上调整屏幕排列。
4. 自动发现使用 Bonjour / Avahi 和局域网组播。若列表中找不到 Mac，可在 Fedora「手动连接」输入 Mac 局域网 IPv4 地址或主机名，选「设备码配对」。更多排查与往返测试见[双机验收步骤](QtQuick-Two-Macs.md)。

## 本地构建

在 Fedora 44 或 45 设备上第一次构建时先安装 Git 并检出功能分支，之后可以直接更新该分支。依赖安装需要管理员权限，编译以普通用户进行。

```bash
sudo dnf install -y git
git clone --branch feat/qt-quick-ui --single-branch https://github.com/YuanZishun/deskflow.git
cd deskflow
sudo bash deploy/linux/build-quick-rpm.sh deps
bash deploy/linux/build-quick-rpm.sh all
sudo dnf install ./dist/fedora-$(rpm -E %fedora)-$(uname -m)/deskflow-quick-*.rpm
```

使用 Docker 或 Podman 的构建机可以在仓库根目录运行 `bash deploy/linux/build-quick-rpm.sh container 45 x86_64`。Fedora 44 将版本号改为 `44`，ARM64 用 `aarch64`。脚本使用临时构建容器，测试打包成功后再在干净的同版本容器中安装 RPM，加载九个 QML 页面并检查同包核心。容器只复制 Git 已跟踪的构建输入，不挂载宿主目录。可通过 DESKFLOW_MBEDTLS_ARCHIVE 指定官方源码压缩包，由脚本校验 SHA-256。

在 Apple Silicon Mac 上准备 Qt 6.10.3 桌面 SDK、Qt Shader Tools、OpenSSL 3、Ninja 和 CMake 3.31 后执行以下命令。脚本使用临时构建目录，运行离屏回归、打包、解压并验证签名与 QML，默认不向桌面注入按键。

```bash
QT_ROOT_DIR="$HOME/Qt/6.10.3/macos" OPENSSL_ROOT_DIR="$(brew --prefix openssl@3)" \
  zsh deploy/mac/build-quick-test.zsh dist
```

macOS 产物使用临时签名，未经公证。RPM 为测试包，未使用发行版签名。安装冒烟测试不验证真实局域网、输入权限或键鼠注入。请仅使用可信构建产物，各端独立初始化配置，不复制 TestProfile 或私钥。
