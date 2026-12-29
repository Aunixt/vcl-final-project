# 第八阶段 · 工程回归与交互检查

[项目首页](../README.md) · [架构与代码导航](architecture.md) · [数值核对脚本](../tools/check_regression.py)

在同一台 Windows 机器上分别运行重构前的 `3e1d7bd` 和本阶段的代码提交 `f1ce979`，导出七份 CSV。**去掉计时列后，1,861 行数据逐字段完全一致。** 这说明本轮夹具和界面调整保留了这批实验的数值结果。算法本身的正确性另由[解析算例](verification.md)、[材料实验](phase4.md)和[接触测试](phase6.md)检查。

## 复现

使用 [README 的 Windows 配置步骤](../README.md)选择工具链和图形开关。在工程根目录用 PowerShell 执行以下命令。脚本需要 `python.exe`，核对 CSV 无需安装绘图库。

```powershell
& .\tools\run_regression.ps1
```

[回归脚本](../tools/run_regression.ps1)构建全部目标并运行七组测试，随后检查 OpenGL、回放交互、生成数值结果并核对仓库中的数据。任一步失败会停止，输出保存在 `build/regression/`，回放画面在其中的 `viewer/`。如果配置为 `--viewer=n`，运行 `& .\tools\run_regression.ps1 -SkipGraphics`。此时跳过两项显卡检查。

### 交互与边界条件

| 复查方法 | 预期行为 | 自动检查 |
| --- | --- | --- |
| 剪切或扭转到保持阶段，选择力或扭矩曲线，再用鼠标拖动表面 | 松开上夹具，原曲线、图例和悬停读数仍对应同一测量轴。重置自由拖动场景后重新记录竖向恢复力 | [曲线历史](../tests/interaction.cpp)与[鼠标拾取](../tests/viewer_smoke.cpp) |
| 循环播放至第 108 步，在进入下一物理步前暂停，再恢复播放 | 暂停保留从第 0 步到第 108 步的全部 109 个采样点。恢复后新一轮从第 0 步开始 | [接触回放](../tests/viewer_smoke.cpp) |
| 关闭模型的翻转保护，修改压缩比例，点击“加载默认”并应用 | 加载比例恢复到 25%，翻转保护仍关闭 | [参数和模型切换](../tests/viewer_smoke.cpp) |
| 在第 49 步释放上夹具时通过测试传入非法迭代次数，再用合法参数重试 | 两个样品同时退回第 48 步的运动状态和固定点集合，重试时同步释放上夹具 | [释放与回滚](../tests/interaction.cpp) |

[场景层](../src/scenarios/comparison.cpp)分别记录本轮初始场景和当前交互模式。[曲线定义](../src/viewer/curve.hpp)根据初始场景确定读数，避免拾取后把历史扭矩改画成竖向力。[夹具](../src/scenarios/compression.cpp)统一处理压缩、拉伸、剪切和扭转的目标运动。时间轴、阴影区间和面板时间共用物理步长及加载阶段定义。

## 数据对照

下面两列分别比较同机重跑的旧版程序，以及开发各阶段时保留的历史表格。每列均排除名称以 `_ms` 结尾的耗时字段。

| 输出 | 数据行 | 与重跑旧版比较 | 与仓库存档的最大绝对差 |
| --- | ---: | --- | ---: |
| [网格、运动与收敛](validation/phase3.csv) | 72 | 一致 | 9.99 × 10⁻¹⁵ |
| [压缩与回弹](validation/phase4/compression.csv) | 432 | 一致 | 9.95 × 10⁻¹⁴ |
| [截面坐标](validation/phase4/sections.csv) | 200 | 一致 | 0 |
| [迭代预算](validation/phase4/budgets.csv) | 12 | 一致 | 0 |
| [五种加载的双样品轨迹](validation/phase6/loads.csv) | 1,080 | 一致 | 0 |
| [四种复杂模型与六种载荷](validation/phase7/trials.csv) | 48 | 一致 | 0 |
| [工字梁冲击参数试验](validation/phase7/beam-impact.csv) | 17 | 一致 | 0 |

第三、四阶段的历史表格与重跑的旧版也存在上表所列的浮点差异。默认核对时，仅这两个阶段的存档允许绝对误差不超过 `1e-12`。其他表要求逐字段相同。表头、行数或行内字段数量发生变化都会报错。

若已有同名、同布局的旧版导出目录，可加 `--previous` 进行严格比较。以下示例把旧版数据放在 `build/previous/`。该模式对全部七份表都要求非计时字段文本完全一致。

```powershell
python.exe tools/check_regression.py build/regression --previous build/previous
```

## 实测范围

- 从代码提交导出源码到独立目录，使用本机 Xmake 依赖缓存、MSYS2 UCRT64 和 Release 配置，先以 `--viewer=n` 构建，再启用图形目标。两种配置各通过 7 组测试。尚未验证一台无缓存的新电脑首次联网安装依赖的过程。
- Intel Iris Xe 上通过 OpenGL 3.3 绘制和读回，回放覆盖 1440 × 900、1120 × 740、900 × 590，输出 24 张帧缓冲截图。拖放由 GLFW 回调注入路径，Windows 原生文件选择框仍需手动检查。
- 使用 [Windows 打包脚本](../tools/package_viewer.ps1)重新生成演示包，解压到中文路径，在仅保留系统目录的 PATH 下通过同一套回放。演示包仅含程序、四个模型和操作说明，完整源码工程另行导出。
