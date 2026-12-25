# Deskflow Quick 跨平台测试包

[GitHub Actions](https://github.com/YuanZishun/deskflow/actions) 中的 **Deskflow Quick packages** 随 `feat/qt-quick-ui` 新提交自动运行。一次运行构建一个 macOS 包和三个 Fedora 包。任务相互独立，同分支新提交会取消尚未完成的旧构建。下载已成功任务的产物，请登录 GitHub，打开对应提交的运行详情，在 Summary 中选择匹配的文件。校验值在任务摘要中，产物保留 14 天。

| 目标 | 文件 | 启动方式 |
| --- | --- | --- |
| macOS 15+，Apple Silicon | Deskflow-Quick-macOS-arm64.zip | 解压至内置盘，双击 Deskflow.app |
| Fedora 44，Intel / AMD | 名称含 fc44 和 x86_64 的 RPM | 使用 dnf 安装，启动 Deskflow Quick |
| Fedora 45，Intel / AMD | 名称含 fc45 和 x86_64 的 RPM | 使用 dnf 安装，启动 Deskflow Quick |
| Fedora 45，ARM64 | 名称含 fc45 和 aarch64 的 RPM | 使用 dnf 安装，启动 Deskflow Quick |

不创建 Release，不写 PR、Issue 或评论，不使用个人密钥。在工作流仅存在于功能分支时，需通过 push 触发，也可重跑已存在的运行。GitHub 的手动触发入口要求默认分支包含该工作流。

## macOS 启动与升级

先退出正在运行的 Deskflow，解压后双击 **Deskflow.app** 即可进入新版。首次安装默认使用 `~/Library/Application Support/Deskflow Quick`。从旧测试包升级时，请在原 `Deskflow-Quick` 目录里只替换 `Deskflow.app`，保留旁边的个人 `TestProfile`，应用会继续使用它。两种情况都与日用版 Deskflow 的配置隔离。

如需经典界面，先退出应用，再从包含 `Deskflow.app` 的目录运行 `./Deskflow.app/Contents/MacOS/Deskflow --widgets`。同包的两个界面共用测试配置。原有 `--quick` 参数仍可使用。

## Fedora 安装

先运行 `rpm -E %fedora` 和 `uname -m` 核对版本、架构。Fedora 45 的包依赖 Qt 6.12 和 OpenSSL 4，在 Fedora 44 上请选择 fc44 包。进入下载目录，确保其中只有本次下载的一个匹配包。可先对照任务摘要里的 SHA-256 校验值。

```bash
sha256sum ./deskflow-quick-*.fc$(rpm -E %fedora).$(uname -m).rpm
sudo dnf install ./deskflow-quick-*.fc$(rpm -E %fedora).$(uname -m).rpm
deskflow-quick
```

后续版本的 RPM 发行号取自 GitHub Actions 的运行序号和重试次数。下载较新版本后可用 `sudo dnf upgrade ./实际文件名.rpm` 更新。请不要把多个历史 RPM 一起传给 dnf。

RPM 包名为 `deskflow-quick`，使用系统 Qt 运行库，首次安装需要能连接 Fedora 软件源。可选 `deskflow-quick --widgets` 使用同一测试配置回退到经典界面。关闭原有 Deskflow 后再运行，两个版本共享单实例标识和网络端口。测试配置位于 XDG 配置、状态与缓存目录下的 deskflow-quick 子目录。需要卸载时使用 `sudo dnf remove deskflow-quick`。

在 Wayland 会话中，按系统提示授权远程桌面或输入捕获。桌面环境和 portal 实现会影响实际跨屏能力。macOS 端与 Fedora 端用同一次运行的包，在可信局域网内互相发现，仅发起端输入另一台电脑的设备码。找不到对方时可以手动输入局域网 IP 并选「设备码配对」。详见[实机验收步骤](QtQuick-Two-Macs.md)，其中 Mac 的系统权限设置只适用于 Mac 端。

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
