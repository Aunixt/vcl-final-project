# D5 · 用 Projective Dynamics 模拟三维弹性体

可视计算与交互概论期末项目。用四面体网格和 Projective Dynamics 比较同一载荷下两种材料的形变、恢复力和回弹。

**双样品实验**　支持方块、波纹柱、拱桥、齿轮和工字梁，也可以导入自己的三维模型。两个样品共用几何与加载轨迹，材料各自独立。可做压缩、拉伸、剪切、扭转、落地、球形压入与鼠标拖动实验。

![齿轮扭转 40°，通孔和轮齿随四面体网格变形，双样品同步显示扭矩。](docs/validation/phase7/gear.png)

**快速体验**　构建后运行 `xmake.exe run pd_viewer`。选“拱桥”和“剪切”，按 J 显示局部体积变化。切到“齿轮”和“扭转”，按 W 切换实体、表面线和完整线框。空格暂停，N 单步，F 复位视角。左键拖动，右键旋转，滚轮缩放。[快速操作](docs/quickstart.txt)与[第七阶段验证](docs/phase7.md)提供更多示例。

**模型导入**　从 Windows 文件选择器打开，或将文件拖到程序窗口。支持文本格式 Medit `.mesh`、TetGen `.node` 与 `.ele`、Gmsh 2.2 `.msh`，以及单个闭合 OBJ 表面的体素近似。程序将模型等比缩放到单位高度，保留 Y 轴朝上。详见[输入限制、夹具与测量](docs/phase7.md)。

**方块落地实验**　两个样品在第 16 步首次接触地面。B 加了体积保持项，接触力峰值提前 5 步出现。整个过程中，A 和 B 的最小单元体积比分别为 0.450 和 0.836。这里的力和位移都使用模型单位。

**压缩实验**　保持末步，体积项让中部宽度增加约 12%。只加应变项的方块外形与基线接近，顶面弹性恢复力却从 15.20 增至 33.00 个模型单位。详见[实验报告与曲线](docs/phase4.md)。

## 从哪里开始

| 文档 | 可以回答的问题 |
| --- | --- |
| [开发框架与软件架构](docs/architecture.md) | 各层如何分工？谁持有物理状态？哪些参数会使预分解失效？ |
| [算法笔记](docs/projective-dynamics.md) | 怎样从隐式欧拉得到局部投影和全局方程？四面体、夹具和碰撞如何装配？ |
| [手算与数值核对](docs/verification.md) | 只有一个四面体时，矩阵、形变和能量应该是多少？怎样检查行列约定？ |
| [第三阶段数值报告](docs/phase3.md) | 多单元如何验证？一次时间步要迭代几轮？两种网格各要花多少时间？ |
| [第四阶段材料对照](docs/phase4.md) | 压缩时为何向侧面鼓起？体积保持和应变限制分别如何影响恢复力和回弹？ |
| [第五阶段桌面演示](docs/phase5.md) | 怎样切换视图、调整材料、联动拖动和读取实时曲线？怎样复测交互？ |
| [第六阶段碰撞与加载](docs/phase6.md) | 如何比较落地、压入和不同夹具运动？接触力、扭矩和穿透误差怎样核对？ |
| [第七阶段复杂模型](docs/phase7.md) | 如何导入外部体网格？怎样测量非规则模型？怎样发现和处理强冲击下的单元翻转？ |
| [第八阶段工程回归](docs/phase8.md) | 怎样复查交互边界条件、回放演示并核对重构前后的数据？ |
| [四篇论文及阅读位置](references/README.md) | 哪些公式来自原论文？怎样查到作者公开的全文及准确出版信息？ |

## 在 Windows 上构建和验证

本机已验证 Xmake 3.1.1、MSYS2 UCRT64 的 GCC 15.2.0 和 Windows x86-64。使用 PowerShell，在本仓库根目录执行以下命令。其他机器需先安装 [Xmake](https://xmake.io/) 和 [MSYS2](https://www.msys2.org/) 的 UCRT64 GCC，将示例中的 UCRT64 目录改为实际路径，并确保 `g++.exe` 和 `xmake.exe` 在 PATH 中。首次配置需要联网获取缺少的依赖。

### 编译并启动桌面演示

运行环境需支持 OpenGL 3.3，并安装微软雅黑或黑体。首次启动默认比较形状恢复和体积保持两种材料。演示、构建和七组 C++ 测试均可单独运行。

```powershell
xmake.exe f -p mingw -a x86_64 --mingw=D:\msys64\ucrt64 -m release --viewer=y -y
xmake.exe build -y -j 3 pd_viewer
xmake.exe run pd_viewer
```

### 验证工程

完成上面的配置后，下面三条命令分别构建全部目标、运行七组无窗口测试、检查 OpenGL 绘制与读回。

```powershell
xmake.exe build -y -j 3
xmake.exe test
xmake.exe run pd_gl_check
```

要同时回放交互并导出、核对七份 CSV，可在配置后直接运行 `& .\tools\run_regression.ps1`。此脚本另需 PATH 中的 Python 3，数据核对只使用标准库。结果保存在 `build/regression/`，详见[回归步骤及误差标准](docs/phase8.md)。

- `xmake.exe test` 运行已注册的数值测试。`pd_tests` 可直接查看目标值、残差、运动误差和耗时。要保存结果，运行 `xmake.exe run pd_tests --csv "$($PWD.Path)\build\phase3.csv"`。仓库保留一份[实测数据](docs/validation/phase3.csv)。
- `pd_material_tests` 核对材料投影、极端输入、联合装配、恢复力与小网格回弹。`pd_experiments` 生成第四阶段的三份 CSV，绘图方法见[复现说明](docs/phase4.md)。
- `pd_contact_tests` 核对单边接触、摩擦、回弹、拖动、加载与力矩，重放五种新增场景。输出格式见[逐步数据](docs/validation/phase6/loads.csv)。
- `pd_mesh_io_tests`、`pd_obj_tests` 和 `pd_model_tests` 检查外部网格、体素化和双样品场景。带 `--csv` 的模型测试导出[完整试验汇总](docs/validation/phase7/trials.csv)。`pd_impact` 导出[工字梁冲击对照](docs/validation/phase7/beam-impact.csv)。
- `pd_gl_check` 单独检查图形驱动。它在隐藏窗口中创建 OpenGL 3.3 Core 上下文，用 ImGui 绘制矩形，读回中心和背景像素后退出。通过时打印显卡、OpenGL 版本和 `PASS`。
- `pd_viewer` 启动三维演示。追加 `--smoke "$($PWD.Path)\build\viewer-smoke"` 可以回放交互并保存帧缓冲图像。
- 只验证数值计算时，将配置命令中的 `--viewer=y` 替换为 `--viewer=n`，随后执行构建与数值测试，跳过 `pd_gl_check` 和 `pd_viewer`。拾取和拖拽的数值测试仍可运行。

**本地演示包**　在 Release 构建后运行 `& .\tools\package_viewer.ps1`，生成 `build/D5-Viewer-Win64.zip`。保留完整目录解压即可运行。版本库保留源码、模型、打包脚本、数据和截图，生成的压缩包只存放在本机。

[构建文件](xmake.lua) 指定直接依赖的版本。默认图形构建使用 [版本锁](xmake-requires.lock)，纯数值配置只请求固定版本的 Eigen，保留图形构建的锁文件。构建产物写在 `build/`。课程选题网页和论文的本地副本保留在工作目录，第三方依赖使用 Xmake 自身的包缓存。

## 首个演示设计

**同一个方块，为什么有时被压扁后向两侧鼓起，有时整体缩小？**

用相同网格、质量、时间步和夹具运动，压缩两个四面体网格构成的软方块。两者使用相同的形状恢复项，分别赋予不同的体积保持权重。先同步压缩，再释放上端，观察横向变形和回弹。显示每个单元当前体积与静止体积之比，搭配剖面或表面着色，让差别既能看到也能测量。

这个方案参考了主论文图 7。预设位置的夹具可让实验重复进行，首轮验证不需要引入动态碰撞。材料参数用于比较该模型的行为，未针对真实材料做标定。

[论文索引](references/README.md)列出了原文链接和阅读位置。编译与运行无需下载论文。
