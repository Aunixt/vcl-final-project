# 论文与阅读索引

读主论文时可以先看 PDF 第 4 页的算法 1，再回到第 3 页看能量，最后将第 6 页的四面体模型与第 11 页的投影公式对照。页码按下列作者公开的 PDF 从 1 起算。

| 文献 | 与实现直接相关的部分 | 本地副本，位于 `references/papers/` |
| --- | --- | --- |
| **[PD14]** Bouaziz, Martin, Liu, Kavan & Pauly. [Projective Dynamics: Fusing Constraint Projections for Fast Simulation](https://users.cs.utah.edu/~ladislav/bouaziz14projective/bouaziz14projective.pdf). ACM TOG 33(4), 154, 2014. [DOI](https://doi.org/10.1145/2601097.2601116) | §3.1–3.3 推导时间步和全局方程，§5.1–5.2、附录 A 给出应变和体积投影，§6、§8–9 讨论碰撞、预分解及局限。图 7 和图 12 分别启发材料对比与收敛实验。 | `2014-bouaziz-projective-dynamics.pdf` |
| **[MS13]** Liu, Bargteil, O’Brien & Kavan. [Fast Simulation of Mass-Spring Systems](https://cal.cs.umbc.edu/Papers/Liu-2013-FSO/Liu-2013-FSO.pdf). ACM TOG 32(6), 214, 2013. [DOI](https://doi.org/10.1145/2508363.2508406) | 第 3 页 §4，式 (9)–(14)。用一条边理解辅助变量如何把非线性弹性势拆成两步。 | `2013-liu-mass-spring.pdf` |
| **[PBD06]** Müller, Heidelberger, Hennix & Ratcliff. [Position Based Dynamics](https://matthias-research.github.io/pages/publications/posBasedDyn.pdf). VRIPHYS 2006, 71–80. [DOI](https://doi.org/10.2312/PE/vriphys/vriphys06/071-080) | 第 3–5 页 §3。对照投影时是否直接修改共享顶点，以及最后如何恢复速度。这里读的是 2006 年会议版，PD14 引用的是 [2007 年期刊版](https://doi.org/10.1016/j.jvcir.2007.01.005)。 | `2006-mueller-position-based-dynamics.pdf` |
| **[QN17]** Liu, Bouaziz & Kavan. [Quasi-Newton Methods for Real-Time Simulation of Hyperelastic Materials](https://tiantianliu.cn/papers/liu17quasi/liu17quasi.pdf). ACM TOG 36(3), 23, 2017. [DOI](https://doi.org/10.1145/2990496) | 第 4–5 页，§3–4。把 PD 一轮更新写成用常量正定矩阵近似 Hessian 的一步，解释收敛速度和材料范围。 | `2017-liu-quasi-newton.pdf` |

## 对照阅读

1. **局部投影的结果存在哪里？** PBD06 中，顺序处理的约束直接修正预测位置。PD14 为每个约束单独保存投影目标，各单元可以暂时互相矛盾，再由一次全局求解决定共享顶点的位置。
2. **从弹簧到实体改了什么？** MS13 将边向量投影到静长球面。PD14 的实体单元把形变梯度投影到旋转集合、允许的拉伸范围或给定的体积比。全局方程仍是带惯性项的加权最小二乘。
3. **为什么会快，何时会慢？** QN17 揭示了常量矩阵承担的曲率近似。一次迭代便宜，但高刚度、大网格或高精度要求可能需要更多轮。比较时应同时记录误差和用时。

## 版本与来源

本地 PDF 为公开的作者稿或机构存档。MS13 和 QN17 的作者稿保留了出版前的占位信息，引用以正式记录为准，尤其不要沿用 QN17 作者稿首页的 DOI。可交叉核对 [MS13 作者项目页](https://jamesobrien.com/papers/Liu-FSM-2013-11/index.html)、[PD14 作者项目页](https://users.cs.utah.edu/~ladislav/bouaziz14projective/bouaziz14projective.html) 和 [QN17 的 EPFL 记录](https://infoscience.epfl.ch/entities/publication/0d69ce9f-f910-4dfa-9437-6a318bf61335)。

Git 保存这个索引和项目自己撰写的推导。本地阅读副本与课程选题网页留在工作目录，不随仓库分发。新检出仓库时可以用表格中的论文标题链接获取相同版本。
