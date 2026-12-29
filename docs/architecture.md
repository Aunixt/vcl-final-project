# D5 软件架构与开发约定

[项目首页](../README.md) · [算法推导](projective-dynamics.md) · [验证算例](verification.md)

**首个目标**是两个受相同夹具驱动的三维弹性方块。固定几何、质量和载荷，只改变体积保持权重。通过表面形状、体积比和回弹轨迹，观察材料参数对形变的影响。

采用独立的 C++20 桌面程序。CPU 负责双精度仿真，GPU 负责显示。数值测试和实验可以在无图形窗口的环境中运行。所有项目源码、测试、资料和构建配置保存在此仓库，第三方库交由 Xmake 管理。

## 1. 技术选型

| 任务 | 选定方案 | 对项目的作用 |
| --- | --- | --- |
| 构建与测试 | [Xmake](https://xmake.io/guide/package-management/using-official-packages) 3.1.1，本机使用 MSYS2 UCRT64 的 GCC 15.2.0 | 配置 C++20、目标依赖、版本锁和数值测试。用 `viewer` 开关隔离图形依赖 |
| 数值计算 | [Eigen](https://libeigen.gitlab.io/eigen/docs-5.0/classEigen_1_1JacobiSVD.html) 5.0.1 | 单元使用固定大小矩阵和 3×3 SVD。全局使用 [稀疏直接求解](https://eigen.tuxfamily.org/dox/group__TopicSparseSystems.html)，一次分解后解三个坐标列 |
| 桌面窗口 | [GLFW](https://www.glfw.org/docs/3.4/context_guide.html) 3.4，GLAD 0.1.36 | 窗口、输入事件、OpenGL 上下文和函数加载 |
| 画面 | OpenGL 3.3 Core，GLSL 330 | 三角形表面、线框、深度测试、方向光阴影和体积比着色。目标机器为 Intel Iris Xe |
| 交互 | [Dear ImGui](https://github.com/ocornut/imgui/wiki/Getting-Started) 1.89.9，启用 GLFW 和 OpenGL3 后端 | 控制仿真、选择显示方式、查看统计。使用同一窗口与渲染线程 |

本机已有上述编译工具。现有依赖足以完成小规模四面体实验，后续是否并行化以局部投影、装配和回代的分项耗时为依据。首版只用一个主线程，先保证输入顺序固定、结果可复核。项目自己实现 PD 的单元能量、投影、装配和时间推进，Eigen 提供矩阵运算。

## 2. 依赖方向与代码归属

箭头表示左侧依赖右侧。仅在图形构建下启用桌面端和 OpenGL 检查。

~~~text
pd_viewer      --> pd_scenarios --> pd_core --> Eigen
pd_experiments --> pd_scenarios
pd_material_tests --> pd_scenarios
pd_interaction_tests --> pd_scenarios
pd_contact_tests --> pd_scenarios
pd_mesh_io_tests, pd_obj_tests --> pd_core
pd_model_tests, pd_impact --> pd_scenarios
pd_tests       --> pd_core
pd_viewer      --> GLFW + GLAD + OpenGL + Dear ImGui
pd_gl_check    --> GLFW + GLAD + OpenGL + Dear ImGui
~~~

| 目标 | 源码位置 | 责任与当前状态 |
| --- | --- | --- |
| `pd_core` 静态库 | `include/pd/`、`src/core/` | 已有四面体网格、形变梯度、最近旋转、体积保持、主伸长限制、质量和刚度装配、已知点消元、稀疏求解、单边接触、时间推进和诊断。无窗口和 GUI 依赖 |
| `pd_tests` | `tests/numerics.cpp`、`tests/dynamics.cpp` | 通过公开接口核对手算、网格和边界条件，验证运动轨迹和迭代收敛，支持导出 [CSV](validation/phase3.csv) |
| `pd_gl_check` | `tests/graphics.cpp` | 已有图形检查。单独请求隐藏窗口，检查绘制结果，依赖图形驱动 |
| `pd_scenarios` | `src/scenarios/` | 管理四种材料、七种场景和共享时间线。采样夹具和障碍物运动，测量形变、顶面力、扭矩和接触 |
| `pd_material_tests` | `tests/materials.cpp` | 测试体积与应变投影、三项装配、回退和四组动态响应 |
| `pd_viewer` | `src/viewer/` | 处理 GLFW 输入、相机、拾取、ImGui 面板和曲线。OpenGL 着色器内嵌于 `render.cpp`，支持抗锯齿、单元着色和完整线框。[回放用例](../tests/viewer_smoke.cpp)通过 `--smoke` 进入同一帧循环 |
| `pd_interaction_tests` | `tests/interaction.cpp` | 无窗口核对屏幕坐标、可见面拾取、拖拽解析解、双样品曲线记录和回滚 |
| `pd_contact_tests` | `tests/contact.cpp` | 验证接触解析解、顶面力与扭矩、加载参数和五种新场景，导出[逐步数据](validation/phase6/loads.csv) |
| `pd_mesh_io_tests`、`pd_obj_tests` | `tests/mesh_io.cpp`、`tests/obj_volume.cpp` | 核对体网格导入、重定向、体素化、拓扑和异常输入 |
| `pd_model_tests`、`pd_impact` | `tests/models.cpp`、`src/experiments/impact.cpp` | 复杂模型的加载回归、夹具读数、模型切换、翻转与冲击参数试验 |
| `pd_experiments` | `src/experiments/` | 无窗口运行四组压缩与回弹，导出参考轨迹、材料层坐标、迭代预算与误差对照 |

**依赖边界**　运行时的状态由场景管理，桌面端读取求解器提交的最新状态。渲染代码可以将坐标转换为单精度，不能回写物理位置。交互动作在下一物理步开始时生效。图形线程内管理所有 GL 资源，先释放资源和界面后端，再销毁窗口。

## 3. 核心数据与求解接口

| 数据 | 生命周期与布局 | 更新规则 |
| --- | --- | --- |
| 静止网格 | $N$ 个三维顶点、$T$ 组四顶点索引、每单元的 `RestTet`、边界三角形及其所属四面体 | 生成时保证正朝向，仅保留出现一次的外表面三角形。模型重建时重新计算 |
| 状态 | 位置 $Q$ 和速度 $V$ 均为逻辑上的 $N\times3$ 双精度矩阵，另存物理步号 | 仅在物理步成功后提交。保存上一步位置用于速度恢复 |
| 材料 | 形状恢复系数、应变限制上下界、体积权重和体积比区间 | 单元系数乘静止体积一次。对照场景明确记录两个实例之间改变的参数 |
| 边界与载荷 | 已知顶点集合、对应目标位置、外力，可选表面拖动的重心坐标和一个平移障碍物 | 每步开始时取同一时刻的输入，整个局部与全局迭代期间保持固定 |
| 稀疏系统 | 自由点映射、$H_{ff}$ 的分解、已知位置的耦合块 $H_{fc}$ 和右端工作区 | 每个模拟实例维护自己的数值分解。两组材料可共享静止几何 |
| 诊断量 | 体积比、最小行列式、翻转数、非线性迭代变化、接触力、穿透、求解与分解耗时 | 标注物理时间，按场景独立记录，供界面与批处理读取 |

### 求解接口

[`TetMesh`](../include/pd/mesh.hpp) 接受正向四面体连接表，也可由 `box` 生成。[求解器](../include/pd/solver.hpp) 共享只读几何，每个实例独立持有 `State` 和数值分解。下面的例子让单位立方体在重力下前进一个物理步。

```cpp
#include "pd/solver.hpp"

int main() {
    auto mesh = std::make_shared<const pd::TetMesh>(
        pd::TetMesh::box({4,4,4}, {1,1,1}));
    pd::Solver solver(mesh);
    pd::StepInput input;
    input.gravity = {0, -9.81, 0};
    auto report = solver.step(input);
    return solver.state().step == 1 && report.nonpositive == 0 ? 0 : 1;
}
```

- 构造时完成第一次 `prepare`。默认参数为 $h=1/60$、$\rho=1$、$k_R=60$。初始位置取静止网格，速度为零。`reset(State)` 可加载指定的位置、速度和步号。
- `StepInput::forces` 是按全网格编号排列的节点力，`gravity` 是加速度。`fixed_positions` 的行顺序与 `fixed_vertices()` 相同，留空会保持上一步已知位置。默认 5 轮，正的 `tolerance` 启用提前停止。全固定时直接应用指定位置。
- `step` 成功后提交状态并返回 `StepReport`。报告包含每轮局部和全局目标值、线性残差、迭代变化、每单元有符号体积比及分项计时。输入、数值或分解失败时抛出异常，保留上次成功的状态和系统。
- 释放时用 `prepare(parameters, remaining_ids)` 传入保留的固定点。此操作保留当前位置和速度。两个实例同步比较时，场景层会处理单方失败，避免展示错开的时间点。

### 材料和场景接口

[`Parameters`](../include/pd/material.hpp) 的 `stiffness` 表示形状权重，`strain` 和 `volume` 依次存储权重、下界和上界。后两项默认权重为零。`project_material` 对同一形变梯度一次分解，返回输入主伸长、各项独立目标及体积投影统计。实际形变通过全局步后的顶点重新计算。

[`CompressionRig`](../include/pd/compression.hpp) 保存只读静止网格和夹持点。用 `compression_samples()` 取得参数组，按 `Solver(rig.mesh(), sample.material, rig.fixed(1))` 建立独立求解器。每次调用 `rig.advance(solver, iterations, tolerance)` 按步号更新夹具并推进一步，再用 `rig.measure(solver, report)` 对同一步结果测量。夹持期结束时由场景释放顶面。对照实例共享网格和输入规则，分别持有自己的状态、局部投影和分解。

[`Loading`](../include/pd/comparison.hpp) 保存两个样品共用的加载参数。切换场景或应用参数会复位两者及曲线。落地释放全部顶点，压头保留底面约束。[`Collider`](../include/pd/contact.hpp) 描述步初位置和步内平移速度。`StepReport::contact` 记录最终受力顶点、法向力、修正前后穿透量与迭代误差。接触和拖动均可复用材料矩阵分解。

**模型切换**　[`load_model`](../src/scenarios/models.cpp) 调用[体网格读取器](../src/core/mesh_io.cpp)或 [OBJ 体素化](../src/core/obj_volume.cpp)，建立单位高度的 `CompressionRig`。夹持区和中截面测量点在静止网格上预计算。`Comparison::replace_mesh` 成功构造新的一对求解器后再替换原状态。渲染器检测共享网格变化，一次性更新线框索引和法线分组。

**翻转保护**　桌面对照通过 `Loading::guard_orientation` 默认启用保护，直接创建 `StepInput` 时默认关闭。PD 末轮后记录 `raw_min_j`，在需要时进行质量加权的局部体积修正，再由最终位置恢复速度。`corrections` 计入每次局部修正。迭代日志和接触乘子对应修正前的求解，详见[冲击对照](phase7.md)。

**分解复用**　$H=M/h^2+\sum_i w_iG_i^\top G_i$。三种体材料共用同一梯度算子。改变位置、速度、外力、夹具目标、允许区间或在固定总权重下重新分配各项权重，不需要重新分解。步长、密度、材料总权重或已知点列表变化时重新装配。更换静止网格时建立新求解器。

[`Comparison`](../src/scenarios/comparison.cpp) 管理两个独立求解器、夹具、拾取点和同步历史。它先保存双样品状态，两个求解与测量均成功才更新显示数据。拖动通过[弹簧秩一更新](phase5.md)复用分解。`Desktop` 管理墙钟、界面草稿和相机。批处理与桌面程序调用相同的 `CompressionRig`。`ClampMotion` 只指定上夹具目标，夹具从静止位置计算每一步的绝对位移。上夹具释放失败时，两边同时恢复固定点和运动状态。

### 桌面端代码导航

- [窗口入口](../src/viewer/main.cpp)负责窗口、输入缩放和帧循环。[桌面控制器](../src/viewer/desktop.cpp)处理相机、拾取、时间累积和场景绘制。
- [通用控件](../src/viewer/widgets.cpp)提供逻辑像素布局和绘制函数。[侧栏](../src/viewer/inspector.cpp)区分待应用草稿、已生效的材料与加载设置。
- [时间线](../src/viewer/timeline.cpp)使用求解器步长换算秒数。[曲线定义](../src/viewer/curve.hpp)将图例和测量字段配对。当前交互模式可变，整轮试验的测量轴保持不变。

## 4. 一帧如何运行

1. 桌面端收集输入。ImGui 正在处理鼠标或键盘时，避免同时触发镜头或拾取。拾取使用边界三角形的顶点编号与重心坐标，按下时确定，拖动期间只改目标。
2. 桌面时钟按倍率累加时间。固定 $h=1/60$ 秒，每个显示帧最多推进 4 步。暂停时清除积压时间，单步只推进一次 $h$。超出预算时丢弃积压的整步，保持模拟步长固定。
3. 每步先按物理步号采样夹具轨迹，再计算一次预测位置。所有单元读取同一份当前迭代位置，独立投影。把贡献汇总后解三列右端。若存在障碍物，每一轮全局步都用投影 Gauss–Seidel 修正接触。默认每步 5 轮。
4. 若开启保护，先检查并修正过小的有符号体积比。再更新速度和诊断量。以 $J_e=\det F_e$ 表示单元有符号体积比，用静止体积加权得到总体积比。额外报告最小 $J_e$ 和 $J_e\le 0$ 的单元数，避免局部翻转被平均值掩盖。
5. 按样品上传几何，先生成光源深度图，再绘制地面、表面和线框。两个样品共用相机、色标和时间轴。界面叠加接触标记、统计曲线和控件。

批处理路径按物理步号推进，直接调用场景层，不使用墙钟积压策略。每组实验记录网格、质量、步长、材料参数、约束和迭代轮数，分别计时预处理、局部步和全局步。

## 5. 分阶段验证

| 阶段 | 判断依据 | 状态 |
| --- | --- | --- |
| 环境与单元 | 非正向或塌陷的静止单元被拒绝，旋转平移与尺度变化检查通过。SVD 与稀疏求解复现第二个手算例，并复用分解求第二组右端 | 已验证 |
| 图形链路 | 在隐藏窗口创建 3.3 Core 上下文，ImGui 绘制到 128 × 128 帧缓冲，核对中心和背景像素 | 已验证 |
| 形变求解 | 从一批共享顶点的四面体装配系统。检查已知点消元、刚体静止保持、重力自由落体与迭代目标变化 | [已验证](phase3.md) |
| 材料和夹具 | 对照算例三和混合单元手算验证体积与应变投影。比较四种材料的压缩、回弹、恢复力和迭代误差 | [已验证](phase4.md) |
| 接触与加载 | 平面与移动球面接触、穿透与速度处理、五种新场景、力矩、动态阴影和完整回放 | [已验证](phase6.md) |
| 复杂几何体 | 文本体网格、闭合表面体素化、夹持区与截面测量、四个示例、局部翻转保护与回放 | [已验证](phase7.md) |
| 工程回归 | 独立解压构建、七组测试、交互边界回放、七份 CSV 复核 | [已验证](phase8.md) |
| 首个交互场景 | 两个方块由同一时间线驱动，可暂停、单步、重置、切换材料，支持拾取拖动、局部体积着色、完整线框和实时统计 | [已验证](phase5.md) |

每轴 4 格的规则方块有 125 个顶点和 384 个单元。每轴 8 格时有 729 个顶点和 3072 个单元。结合[网格耗时](phase3.md)和[四组对照](phase4.md)，方块对照采用每轴 4 格、固定步长 $1/60$ 秒和默认每步 5 轮。详见[压缩演示](phase5.md)和[碰撞整帧测量](phase6.md)。
