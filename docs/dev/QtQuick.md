# DeskLink · Deskflow 原生 Qt Quick 实施清单

DeskLink 是基于 Deskflow 的非官方换壳版。下载、平台要求和回退方式见[安装与打包说明](QuickPackages.md)。

基线为 YuanZishun/deskflow 的 master df2e604e7，本地分支 feat/qt-quick-ui。原型资料只读，保留以下校验值作为本地设计基准。

| 确认稿 | SHA-256 |
| --- | --- |
| Deskflow.html | db564bc85cf788d5cecea7f602c6c52c9e2774b14370733acd361709210a7c1e |
| Deskflow-preview.png | 2e2aedd3869b022bf1eb38ba4adee635d1ee1ba64086d22ccb3c08e012f8bf8b |
| Deskflow-QML-Plan.md | 84c9f897a564b6f86bb32f25fe8c6fb33acfc7bacdb1f0bdd4d3cc05f16fd888 |

原型的三机环境、联网结果、设备码和剪贴板样本只用于对照与测试。排除游戏和专注模式。每阶段记录构建、测试、自查和实机缺口。仅在满足所有条件后勾选。

## 进度

单机验证与真实多机验收单独记录。实机操作见 [双机验收手册](QtQuick-Two-Macs.md)。测试使用独立配置，不与日用实例共享信任库。

| 阶段 | 已完成的单机检查 | 仍需实机 |
| --- | --- | --- |
| 1 | 双构建、九页渲染、独立子进程、旧端指纹拒绝和接受、启停清理、快速重启与错误 PID 拒绝 | 获授权的真实键鼠输入与回读 |
| 2 | 两个独立控制器进程走环回配对，轮流担任主机，核对双方角色及对应方向的信任库 | Fedora 44 到 macOS 的手动配对已通过。待验局域网发现、跨机重连与角色互换 |
| 3 | 配置解析、拖放和落点、焦点事件、按设备颜色、边缘效果、控制请求及不可用状态 | 跨屏、编号、屏幕热插拔与真实焦点 |
| 4 | 工位持久化、组合匹配、快捷键试用事件、目标及映射校验 | 系统全局热键、目标应用与实际显示器 |
| 5 | 独立系统粘贴板、规则拦截、手动三种格式、加密环回投送与异常路径 | 被控端操作系统剪贴板与并发键鼠响应 |
| 6 | macOS 权限预检、诊断、隔离启动、构建和打包，Fedora 44 RPM 升级与 Wayland 启动 | Wayland 输入授权、其他 Linux 环境、其他 macOS 版本和 Windows |

## 验收

- [ ] **1 原生入口** — 现有 QApplication 可选 Quick，保留 Widgets。验证浅深色和窄窗、发现和设备页、真实手动 IP/主机名、启停、退出清理、IPC、错误提示、TLS 与明确的指纹信任。进程启动、监听、连接中、已连接分开验收。保留外部配置。
- [x] **2 发现与配对** — 两实例验证发现、可见性、只在发起端输入六位临时码、自动提交、本机码、错误、过期、限次、免码重连、撤销与换证。选择键鼠来源后两端正确就位。未知证书不能静默信任，保留旧端入口。
- [ ] **3 屏幕与控制** — 验证四向拖放、同边分区、预览落点及反向路径通过核心配置解析。三机校验跨屏边界、识别编号、实际控制焦点、独立颜色及菜单栏控制中心。明确旧端支持范围。
- [ ] **4 工位与效率** — 两套工位重启恢复，手动切换、环境关联、失败回滚。验证定向按键、冲突检测、焦点保持、按设备预设和自定义映射。
- [ ] **5 剪贴板与投送** — 逐设备验证双向、单向、禁用、类型、排除应用、暂停、手动发送与工位隔离。无法判断来源时明确降级。文件、文件夹和文本验证接收确认、拒收、重名、进度、取消、中断、键鼠响应。
- [ ] **6 诊断与交付** — 真实记录、超时重试、未登记、重名与版本问题及修复入口。验证独立安装的 QML imports、同包核心、旧入口、平台回归，记录未测平台和回退步骤。

## 执行记录

- 起点检查通过。macOS arm64，源码在 /Volumes，构建放在内置盘独立目录。仅使用隔离配置、证书和信任库执行测试。阶段一复用 Settings、ServerConfig、CoreProcess、IPC、TlsUtility。首阶段保持键鼠协议不变。

### 1 · 原生窗口

- 构建时添加 `-DBUILD_QUICK_UI=ON` 编译 Quick。仅在启用 Quick 的 macOS 应用包中，双击 `Deskflow.app` 默认进入新版，兼容 `--quick`，可用 `--widgets` 进入经典界面。关闭 Quick 构建选项时保留原 Widgets 入口。原 QApplication、单例激活和 /Volumes 检查保留。Quick 在启动键鼠前才请求 macOS 辅助功能权限，关闭主窗结束桌面进程，服务模式沿用原策略。
- 真实手动路径使用 CoreProcess、Settings、ServerConfig、NetworkMonitor 和 IPC。旧端只在用户明确确认未知 SHA-256 指纹后写入对应信任库。未启用 TLS 或指纹验证时拒绝启动。外部配置不作改写。
- macOS arm64，Qt 6.10.3，CMake 3.31.10，Ninja 1.13.2，OpenSSL 3.6.3。Release 构建 Deskflow 和 deskflow-core，验证无 Quick 构建的 --help 与同包二进制。QuickControllerTests 通过，离屏渲染 1010、640、380 三档，覆盖深浅主题、手动地址校验、禁用指纹校验拒启、改名和设置持久化。
- 暂未验证具有系统辅助功能授权时的实际跨机输入、Windows 服务、Linux 及 macOS 实机连接。不授予系统权限，不读取或改写日用配置。

### 2 · 发现

- UDP 239.255.24.80:24801，IPv4 链路内发现，TTL 1，通告只用于寻找端点。隔离环回双实例 DiscoveryTests 已验证发现、去重、过期、撤下和输入边界。真实 LAN、VPN、多网卡与跨平台待测。

### 2 · 身份和连接

- 首次用 24802/TCP 上的独立 TLS 通道配对，使用 Mbed TLS 的 EC-JPAKE 密码认证套件。设备码来自系统随机源，按 5 分钟轮换，最多尝试 5 次，成功即换码。发现消息不含设备码。仅发起端输码，配对后选择键鼠来源或稍后连接。
- 配对记录保存在隔离配置的 tls/paired.json，包含地址、名称、端口和公钥证书。后续请求必须通过双向 TLS 及证书匹配，校验成功后才把对应角色的 SHA-256 指纹加入原核心信任库。已信任的电脑可发起连接、识别和投送请求。隐藏本机关闭入站服务。旧端手动连接保留原指纹核验。
- PairingTests 两端使用独立真实证书和环回套接字，验证本机码、错码、失效、限次、重试、重名、存储失败、免码重连、拒绝换证、撤销与断开恢复。QuickPairingUiTests 验证六位自动提交、失败及角色选择。真实 LAN 键鼠连接及系统授权待测。
- Mbed TLS 3.6.8 的 [EC-JPAKE 开关](https://github.com/Mbed-TLS/mbedtls/blob/mbedtls-3.6.8/include/mbedtls/mbedtls_config.h) 标为实验性。库版本和 SHA-256 固定在 Pairing.cmake。正式发布前需复核安全设计及依赖维护周期。配对最后一次提交遭断网或磁盘错误时可能只在一端留有记录，在保留记录的一侧撤销后重试。IP 变化后可输入新地址重新配对。设备重命名后需在另一端更新配对和布局。取消配对会清除本机对应信任，既有布局仍可保留。

### 3 · 屏幕和焦点

- 在 ServerConfig 中扩展内部网格和右边分段，支持四向选择和拖放、上下交换、单屏两端留白、双屏分界、实时坐标预览与反向路径。复杂网格及外部配置在 Quick 中只读。服务端正在运行时，保存会重启共享。
- 核心通过 IPC 转发服务端初始焦点、实际切屏和强制回到本机事件。Quick 提供控制中心、菜单栏、提示颜色与不抢焦点的短时浮窗。已配对且在线的 Quick 对端可通过独立认证通道识别编号。旧版不支持远程编号。菜单栏、控制中心、设备页与排列页可切换在线目标。桌面子进程用独立的父进程管道接收受限指令，普通 IPC 不接收键盘命令。试用需匹配已保存、单一在线目标的规则。按实际焦点事件更新界面。每块显示器的四条高亮边缘不接收焦点和鼠标事件，不支持的窗口系统降级为应用内提示。
- ScreenLayoutTests 校验 QML 拖放、核心解析、分界重叠、100 个坐标往返、保存恢复及外部配置保护。QuickCoreTests 通过真实子进程和独立 IPC 测试夹具覆盖 hello、监听、连接、客户端列表、焦点变化、拒绝、重试、停止和退出清理。夹具不启动系统键鼠服务。真机焦点、三机热插拔、系统菜单和编号仍需联调。

### 4 · 工位和快捷键

- Workspaces 保存每套内置布局、目标地址、热键、修饰键、剪贴板开关与规则。信任和证书不随工位切换。切换前校验数据，失败时尝试回滚。显示器组合仅保存摘要，默认给出建议。只有显式开启、共享停用且标识可靠时才自动切换。未接 Wi-Fi 或扩展坞事件。
- Shortcuts 复用 Hotkey、Action 和 KeyboardModifier。区分切换控制及向指定目标发送按键，有录入、冲突检查、目标选择、预设和自定义映射。刷新使用 F5，播放键使用空格。旧界面的复杂操作保留。试用通过核心的事件队列执行，不切换控制的动作只发送目标按键的按下和松开。服务模式和不支持控制管道的旧核心不开放试用。
- WorkspacesTests 覆盖工位隔离、重载、改名、异常回滚、关联冲突和不可靠标识。ShortcutsTests 覆盖真实配置解析、冲突、定向发送声明、映射和 QML 编辑器。系统全局键注册、目标应用接收、焦点保持和真实显示器热插拔待测。

### 5 · 剪贴板与文件

- 主机按设备、方向、格式及总开关控制共享。暂停 10 分钟。手动模式停止对指定设备的自动下发。点击发送纯文本、去除附属元数据的 PNG 或 HTML 源码文本文件，接收方须确认。手动文本最多 64 KiB，其他手动格式最多 16 MiB，并服从剪贴板大小设置。Windows 的应用排除按系统报告的所有者进程和剪贴板序列校验，尚未在 Windows 实测。macOS、Linux 不能可靠确认来源，界面不允许新增应用排除项。已有排除项而来源未知时拦截，远端数据同样按来源未知处理。旧端可能已把数据上传到主机才经过类型过滤，不能把该功能当作客户端的数据防泄漏措施。
- 文件、文件夹、文本通过独立的双向 TLS 通道投送。接收前展示名称和大小，目录清单随请求发送。用户确认后以分块、逐块确认方式传送内容。目标重名拒收，不覆盖文件。单文件或文件夹合计上限 256 MiB，文本 64 KiB。文件夹只传可见项，最多 128 项、12 层，清单最大 11,500 字节，拒绝符号链接。只保留最近一次投送结果。
- ClipboardPolicyTests 覆盖方向交集、格式过滤、非法规则、暂停、手动禁自动下发、工位切换。TransfersTests 使用真实 mTLS 环回校验二进制、空文件、中文路径、空目录、文本、拒收、重名、取消、中断、越界路径和链接拒收。双机传输并发键鼠响应、权限和平台文件系统差异待验证。

### 6 · 构建、诊断与回退

- 诊断页手动检查核心路径、网络、证书和配置。依据 IPC 和核心日志显示版本、已登记名称、重名、网络错误和重试。连接记录在当前会话中保留最近 60 条，不写入剪贴板内容或设备码。macOS 分开显示当前应用的辅助功能、发送和监听状态，支持显式检查辅助功能授权。测试进程的权限不代表安装包的权限。
- 安装时向 macdeployqt 和 windeployqt 提供 QML 目录，macOS 同包部署核心。使用具名签名时保留 hardened runtime，未配置身份的本地 Quick 包仅做 ad-hoc 签名。未公证，未用于正式分发。检查了本机 SDK 中数据库驱动的非必需依赖，临时 SDK 中移开了 Mimer 插件，未变动系统 Qt 或 Homebrew。
- 实机验证范围见下方 Fedora 44 配对记录。Windows 的两种运行模式、平台权限、目录原子重命名和不同 DPI 的真实多屏仍需单独验证。

## Fedora 44 与 macOS 配对回归

- 在 Fedora 桌面代理环境中，手动输入局域网地址和六位设备码后，Qt 报 `UnsupportedSocketOperationError`，接收端没有收到 TCP 连接。只在隔离测试进程移除代理变量即可完成配对。旧版没有在输入弹窗里明确显示这次失败。
- 设备发现和配对监听使用本地接口。发往私有、环回、链路本地地址、单段主机名及 `.local` 主机的请求使用直连。公网地址和其他域名沿用现有代理设置。六位自动提交，回车或「配对」可手动重试。失败后在当前弹窗显示原因。
- `13a0d8f3f` 在 macOS arm64 通过 42 组 CTest，三项真实按键注入按默认策略跳过。Fedora 44 x86_64 使用同一提交的测试程序，分别在 GNOME 用户会话和 SSH 环境保留原有代理，通过离屏 QML 输入 Mac 局域网地址与临时码，双方完成认证并保存临时身份，发起端进入键鼠选择页并选中对方。两次均使用独立目录、证书和动态端口，未启动键鼠服务。
- Fedora 44 从 Quick RPM 4.1 升级至 6.1，文件校验、启动自检、Wayland 启动和监听检查通过。Fedora 可主动访问 Mac 的 TCP 24802 和 24800，无需更改 Fedora 入站规则。实际桌面授权、键鼠跨屏与反向连接需另验。

### 实机连接和自动发现

- 已实测 Fedora 44 和 macOS 两端均能完成配对、保存身份。两端都选共享本机键鼠时只有监听，没有主动发起的核心连接。在 Fedora 停止空闲监听，从「我的设备」选择 Mac 的键鼠后，双方再次通过身份验证，键鼠核心建立了同一条 LAN 连接。鼠标切屏、键盘输入和剪贴板内容仍需人工核验。
- 默认显示局域网 IPv4，排除虚拟网桥和隧道接口。「连接诊断」保留完整地址列表。监听范围独立于显示地址。空闲监听可从选择键鼠的弹窗内停止，已有客户端或投送任务时保护当前会话。
- 使用 Bonjour 和 Avahi 浏览 `_deskflow-q._tcp.local.`，保留原局域网组播及手动连接。仅在允许被发现且配对入口可用时通告名称和临时标识。按网卡限制候选地址，设备码与凭据不参与发现。无论哪种发现方式，设备仍须单独配对。已配对的电脑在「我的设备」中显示。
- `bf0b6cb0e` 在 macOS arm64 通过 42 组 CTest，3 个真实按键注入用例按默认策略跳过。Fedora 44 x86_64 运行同提交的 DiscoveryTests，9 项通过。两端并行运行 `DiscoveryTests --check-lan 对方IPv4`，均返回 0。该参数仅用于比对发现结果，不作为探测目标。测试使用独立发现端口，不连接真实键鼠核心。
- 第 7 次构建的三个 Fedora 目标均通过容器内编译、测试、全新安装和启动自检，自动发布至 `quick-preview`。已从公开页面下载 Fedora 44 x86_64 安装包并比对校验值。macOS 云端排队期间，本机打包通过签名、解压运行、无私有配置和校验值检查。保留用户原有的键鼠连接，不在共享中替换可执行文件。

### 1.27.1 发布验收

- 每种 CPU 架构仅在 Fedora 44 编译一次。用两个全新的容器分别验证 Fedora 44 和 45。核对架构、系统版本、同一 SHA-256、实际安装版本、Qt 与 OpenSSL 依赖、核心和经典入口、Quick 界面离屏启动。失败时禁止上传该架构的 RPM。
- macOS 验证 DMG 的只读挂载、Applications 链接、应用签名和版本。复制应用到隔离的内置盘目录，推出镜像后验证启动。真实桌面首次授权和跨屏体验仍需实机验收。

### 1.27.2 自动回连和输入诊断

- 测试环境保留了原入站策略。两次从 macOS 的离屏扫描页选择 Fedora 44 的临时设备，配对和后续双向认证的识别命令均成功，每次分别观察到两次回连。测试使用独立配置和临时证书，不启动实际键鼠服务。
- 回环测试覆盖回连邀请的来源、时效、限频、防重放和错码拒绝，另验证备用键鼠传输的授权、背压、断开及重启。原键鼠协议继续使用 TLS。无公共服务器或中继。
- 键盘修复覆盖虚拟键盘晚于鼠标就绪、暂停恢复、设备重建和 Mac 布局缺失。应用可查看脱敏日志和防火墙建议。合成测试和离屏启动不能替代真机跨屏输入，按[双机验收手册](QtQuick-Two-Macs.md)复验。

## macOS 按键注入排查

三条失败路径都已正确生成键码，随后报告 HID 发送失败，最后读不到目标按键。单独的只读探针对比了相同程序在两种环境下的行为。没有向日用桌面发送按键或改动系统授权。

| 检查 | 受限沙箱 | 沙箱外 |
| --- | --- | --- |
| IOServiceOpen 打开 HID 事件驱动 | 0xe00002e2，不允许 | 成功 |
| GetKeys 对两种相反填充值的写入 | 16/16 字节均未改写 | 0/16 字节保留两种填充值 |
| AXIsProcessTrusted / CGPreflightPostEventAccess | 0 / 0 | 0 / 0 |
| IOHIDCheckAccess 的 PostEvent 枚举 | 1，Denied | 1，Denied |

1. 沙箱限制了驱动和按键读取。原来的 GetKeys 输出未初始化，导致失败时可能把栈上的旧值当成按键。生产路径现在先清零，保留 HID 返回码并继续原有 Quartz 回退。
2. 在已编译的 OSXKeyStateTests 进程内再次预检，沙箱外同样没有真实发送授权。延长等待时间不能消除此限制。未主动给测试进程授予权限。
3. 原测试右 Shift 也期望左 Shift 的 57，右侧实际映射为 61。测试现在分别使用 kVK_Shift、kVK_RightShift 加 Deskflow 偏移。真实测试先确认独立 Cocoa 输入框获得焦点，使用有界轮询和退出清理，不再向前台补发退格。
4. 默认测试截获真正构造好的 HID 参数和 Quartz 事件，检查两侧 Shift、字符、组合、不可用的按键回读、回退与中断释放。独立桌面上的真实测试仍保留为 fakePollShift、fakePollChar、fakePollCharWithModifier，需显式设置 DESKFLOW_TEST_NATIVE_KEYS=1，预检失败或离屏时明确跳过。该标志不授予权限。不要在日常工作桌面运行实际注入。

## 本机复验

日常打包优先使用 [跨平台打包指南](QuickPackages.md) 中的脚本。下面列出拆开的复验步骤。

要求 CMake 3.24+、Qt 6.7+ 的 Widgets、Network、LinguistTools、Quick、QuickControls2、Svg、Test 和 macdeployqt、OpenSSL 3。关闭 BUILD_QUICK_UI 时不下载配对库。可用 FETCHCONTENT_SOURCE_DIR_MBEDTLS 指定已解压的 [Mbed TLS 3.6.8 发布包](https://github.com/Mbed-TLS/mbedtls/releases/tag/mbedtls-3.6.8)。省略时按固定校验值下载。本机的 OpenSSL 静态库以 15.0 为最低目标，Qt 框架为 13.0，测试包显式指定 15.0，避免继承主机的 27.2。

```sh
# 从仓库根目录运行，QT_ROOT_DIR 指向已安装的 Qt macOS SDK
D=$(mktemp -d /private/tmp/deskflow-quick.XXXXXXXX)
export PATH="$QT_ROOT_DIR/bin:$PATH"
export XDG_CONFIG_HOME="$D/config" XDG_STATE_HOME="$D/state"
cmake -G Ninja -S . -B "$D/mac15" -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_QUICK_UI=ON -DSKIP_BUILD_TESTS=ON -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DOPENSSL_ROOT_DIR="$(brew --prefix openssl@3)"
cmake --build "$D/mac15" --target Deskflow deskflow-core src/unittests/all -j 7
# 直接编译译文，避免默认 app_translations 回写 .ts 文件
TR="$D/mac15/bin/Deskflow.app/Contents/Resources/translations"
mkdir -p "$TR"
for lang in en zh_CN ja ko ru es it; do
  lrelease -silent "translations/deskflow_$lang.ts" -qm "$D/mac15/translations/deskflow_$lang.qm"
  cp "$D/mac15/translations/deskflow_$lang.qm" "$TR/"
  cp "$QT_ROOT_DIR/translations/qtbase_$lang.qm" "$TR/qt_$lang.qm"
done
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir "$D/mac15/src/unittests" \
  --output-on-failure --timeout 60
qmllint src/lib/gui/quick/qml/*.qml
cmake --install "$D/mac15" --prefix "$D/mac15-package"
mkdir -p dist
python3 -m venv "$D/dmg-tools"
source "$D/dmg-tools/bin/activate"
python3 -m pip install --require-hashes -r deploy/mac/requirements-dmg.txt
zsh deploy/mac/package-quick-test.zsh "$D/mac15-package/Deskflow.app" dist/DeskLink-macOS-arm64.dmg
```

退出同机的 Deskflow 或 DeskLink 后打开 DMG，将 DeskLink 拖到「应用程序」，推出镜像并从内置盘启动。默认配置位于 `~/Library/Application Support/Deskflow Quick`。每台电脑独立生成证书并保管私钥。同包的 Widgets 与 Quick 共用测试配置和单实例限制。回退时先退出应用，再运行 `/Applications/DeskLink.app/Contents/MacOS/Deskflow --widgets`。

## 首次本机验证记录（启用自动打包前）

- [x] 在 macOS 27.2 arm64、Qt 6.10.3 上完成 Release 双构建。关闭 Quick 后，Widgets 与核心仍能链接，帮助和版本命令可用。新包的 GUI 和核心均以 macOS 15.0 为最低构建目标，未在 15.0 设备上实测。
- [x] 使用 15.0 目标的全量 CTest 运行 42 个可执行文件，42 组通过。QtTest 汇总 322 项通过、0 项失败、3 项跳过，含初始化和清理。跳过项仅为上述真实按键注入。以 DESKFLOW_TEST_NATIVE_KEYS=1 加强制离屏模式执行，先由权限预检拒绝。未排除任何测试组。另一个构建目录也完成了 42 组全量回归。
- [x] OSXClipboardTests 使用系统提供的临时唯一粘贴板，不清空日用剪贴板，5 项通过。QuickSessionTests 在两套临时配置上使用真实双向 TLS 和独立控制器进程，覆盖两种角色、信任落盘、拒绝输入权限、旧端指纹拒绝后再确认、文本投送与撤销。仅键鼠服务边界使用独立 IPC 子进程夹具。未把客户端或服务端的测试输出当成真实硬件验证。
- [x] Qt Quick 九页三档宽度、三机配置渲染、焦点反馈和快捷键事件队列通过。全量 qmllint 和 git diff --check 通过。构建使用的 clang-format 对原有 OSXKeyState.cpp 的静态映射表格式有意见，保留原表未改，新增文件及该文件修改范围检查通过。
- [x] 已安装并重新解压 ZIP，签名深度检查、两个二进制的版本命令、目录样本比对均通过。包中没有 TestProfile、PEM 或信任库。离屏加载解压包的 Qt 框架和 QML modules，QuickControllerTests 6 项通过。动态库跟踪显示由 SDK 补充的只有 QtTest 和离屏平台插件。
- [ ] 本轮保留了正在运行的 NativePreview 实例，未单独验证新版 Cocoa 主窗。实机验收时需确认双击直接进入 Quick，`--widgets` 可回退，旧测试配置和全新配置均与日用版隔离。
- [ ] 实际键鼠注入、跨机连接、控制目标、系统剪贴板互通与投送期间输入响应仍需双机。双目标同边分区的实机回程需要第三台。Windows、Linux、Intel Mac 及其他 macOS 版本未验证。详见 [双机验收手册](QtQuick-Two-Macs.md)。
