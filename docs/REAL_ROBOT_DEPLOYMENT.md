# 宇树 Go2 实机 3D 导航部署指南

## 系统概述

本系统将仿真环境中的 3D 导航（ego_planner + PCT_planner）部署到真实的宇树 Go2 四足机器人上。

### 架构图

```
[Go2 机器人]                                    [Livox Mid-360]
    │  运动控制器                                   │ IP: 192.168.1.121
    │  高层: 192.168.123.161:8082                   │ 发送到: 192.168.1.50
    │  低层: 192.168.123.10:8007                    │
    │                                               │
    └──────────────┬────────────────────────────────┘
                   │ 网线直连 (同一根网线，两个网段)
                   │
                   ▼
[笔记本 eno1 有线网口]
    ├── 主 IP:  192.168.1.50/24      ← 接收雷达点云 (Livox 192.168.1.121→192.168.1.50)
    └── 辅助 IP: 192.168.123.162/24  ← 与 Go2 控制通信
         │
         ├── livox_ros_driver → /livox/lidar (PointCloud2)
         ├── Fast-LIO         → /Odometry + /cloud_registered
         ├── ego_planner      → 3D栅格地图 + B样条轨迹规划
         ├── traj_server      → /cmd_vel @ 10Hz
         └── twist_sub        → Go2 HighCmd UDP @ 500Hz
```

---

## 一、硬件准备

### 1.1 网络连接

**网络拓扑**: 笔记本通过一根网线同时连接 Go2 和 Livox Mid-360 雷达，两个设备在不同网段：

| 设备 | IP 地址 | 笔记本接收/发送 |
|------|---------|-----------------|
| Livox Mid-360 雷达 | `192.168.1.121` | → 发送到笔记本 `192.168.1.50` |
| Go2 高层控制 | `192.168.123.161` | 笔记本发送 HighCmd 到 `192.168.123.161:8082` |
| Go2 低层控制 | `192.168.123.10` | (高层模式下不需要) |

**笔记本有线网口 eno1 需要配置两个 IP**:

```bash
# 主 IP: 接收雷达数据 (通常系统已自动配置)
sudo ip addr add 192.168.1.50/24 dev eno1

# 辅助 IP: 与 Go2 通信
sudo ip addr add 192.168.123.162/24 dev eno1

# 验证
ip addr show eno1 | grep inet
# 应看到 192.168.1.50 和 192.168.123.162 两个 IP
```

**如需持久化** (编辑 `/etc/netplan/01-netcfg.yaml`):

```yaml
network:
  version: 2
  renderer: networkd
  ethernets:
    eno1:
      dhcp4: no
      addresses:
        - 192.168.1.50/24
        - 192.168.123.162/24
```

应用: `sudo netplan apply`

验证: `ping 192.168.123.161`

### 1.2 LiDAR 安装

| 参数 | 数值 |
|------|------|
| LiDAR 型号 | Livox Mid-360 |
| 安装位置 | Go2 顶部安装板 |
| 偏移量 (base_link → lidar) | `X=0.187m, Y=0, Z=0.0803m` |
| 旋转角度 (RPY) | `Roll=0°, Pitch=13°, Yaw=0°` |
| 雷达离地高度 | ≈ 0.43m |

> **前倾 13° 的影响**: 雷达在前方约 1.86m 处才能看到地面。1.86m 内为地面盲区，需依赖历史地图数据。

### 1.3 Go2 配置

1. **关闭自带避障**: 通过宇树手机 App → 设置 → 避障 → 关闭
2. **切换为移动模式**: 确保 Go2 处于可接收 `HighCmd` 的高层控制模式
3. **遥控器待命**: 始终将遥控器放在手边，测试前确认急停按钮可用

---

## 二、软件准备

### 2.1 编译工作空间

```bash
cd ~/3d-navi

# 删除旧构建 (如需要)
sudo rm -rf build devel

# 编译 (根据 GPU 架构选择 CMAKE_CUDA_ARCHITECTURES)
catkin_make -DCMAKE_CUDA_ARCHITECTURES=86
```

### 2.2 安装 Fast-LIO

Fast-LIO 需要另外安装，参考 [FAST-LIO 仓库](https://github.com/hku-mars/FAST-LIO)。

关键配置:
- LiDAR topic: `/livox/lidar`
- IMU topic: `/livox/imu`
- 输出 odometry topic: `/Odometry`
- 输出点云 topic: `/cloud_registered`

### 2.3 验证 Fast-LIO

启动 Fast-LIO 后确认以下话题有数据:
```bash
rostopic hz /Odometry          # 应稳定输出 ~10-50Hz
rostopic hz /cloud_registered   # 应有点云数据
rosrun tf view_frames           # 检查 TF 树: odom → base_link → lidar
```

---

## 三、启动导航系统

### 前置条件确认

```bash
# 1. 确认网络 IP 配置正确
ip addr show eno1 | grep inet
# 应看到: 192.168.1.50/24 和 192.168.123.162/24

# 2. 确认雷达可达
ping -c 2 192.168.1.121

# 3. 确认 Go2 可达 (可能需要 sudo ip addr add 192.168.123.162/24 dev eno1)
ping -c 2 192.168.123.161
```

### 终端 1：启动 Livox 雷达驱动

```bash
cd ~/3d-navi
source devel/setup.bash

# 启动 Livox ROS 驱动 (接收雷达原始 UDP 数据)
# 雷达 IP 192.168.1.121 → 笔记本 192.168.1.50
roslaunch livox_ros_driver livox_lidar.launch
# 确认 /livox/lidar 话题有数据: rostopic hz /livox/lidar
```

### 终端 2：启动 Fast-LIO

```bash
cd ~/3d-navi
source devel/setup.bash

# 启动 Fast-LIO (订阅 /livox/lidar + IMU)
roslaunch fast_lio <你的fastlio启动文件>.launch
# 确认 /Odometry + /cloud_registered 有输出
```

### 终端 3：一键启动导航

```bash
cd ~/3d-navi
source devel/setup.bash

# 如果 Go2 IP 不是默认的 192.168.123.161，通过命令行传入:
# roslaunch unitree_legged_real real_navigation.launch robot_ip_high:=<实际IP>

# 使用默认配置一键启动:
./auto_real.sh
```

### 完整命令汇总

```bash
# ===== 终端 1: Livox 雷达驱动 =====
cd ~/3d-navi && source devel/setup.bash
roslaunch livox_ros_driver livox_lidar.launch

# ===== 终端 2: Fast-LIO =====
cd ~/3d-navi && source devel/setup.bash
roslaunch fast_lio <你的launch文件>.launch

# ===== 终端 3: 导航系统 =====
cd ~/3d-navi && source devel/setup.bash
./auto_real.sh
# 如果 Go2 IP 不同: roslaunch unitree_legged_real real_navigation.launch robot_ip_high:=192.168.x.x
```

---

## 四、操作流程

1. **Go2 上电** → 等待自检完成，确认站立
2. **笔记本连接网线** → 确认 `ping 192.168.123.161` 可达
3. **启动 Fast-LIO** → 确认 `/Odometry` 和 `/cloud_registered` 正常输出
4. **执行 `./auto_real.sh`** → 等待 Rviz 打开
5. **在 Rviz 中设定导航目标**:
   - 点击顶部工具栏 **"2D Nav Goal"**
   - 在地图上点击目标位置并拖拽设定方向
6. **观察 Go2 运动** → 机器人开始自主导航
7. **到达目标后** → Go2 自动停下
8. **紧急情况** → 按遥控器急停按钮 或 在启动终端按 `Ctrl+C`

---

## 五、安全机制

| 安全层 | 机制 | 描述 |
|--------|------|------|
| 遥控器 | 物理急停 | 最高优先级，随时可用 |
| twist_sub 看门狗 | 500ms 超时 | `/cmd_vel` 中断 0.5 秒后自动停车 |
| convert.h 限幅 | ±0.6 m/s, ±0.5 rad/s | 速度硬限制，独立于 planner |
| convert.h 死区 | <0.02 m/s | 微小速度指令自动过滤，防抖动 |
| Go2 自带保护 | 关节力/位置限幅 | 板载控制器最后的运动学保护 |

---

## 六、参数调优

### 6.1 速度与加速度

| 参数 | 默认值 | 说明 |
|------|--------|------|
| `max_vel` | 0.4 m/s | 修改 `run_on_real.launch` 中的 arg |
| `max_acc` | 0.3 m/s² | Go2 trot 步态下须保守 |
| `max_jerk` | 1.0 | 在 `advanced_param.xml` 中修改 |

### 6.2 栅格地图

| 参数 | 默认值 | 说明 |
|------|--------|------|
| `resolution` | 0.15 m | 平衡精度与计算负载 |
| `obstacles_inflation` | 0.2 m | Go2 体宽 ~0.3m 的安全边距 |
| `ground_height` | -0.35 m | 雷达距地面高度 |
| `depth_filter_mindist` | 0.3 m | 过滤自身体点云 |

### 6.3 轨迹优化

| 参数 | 默认值 | 说明 |
|------|--------|------|
| `lambda_z_penalty` | 2.0 | 抑制垂直方向规划 |
| `control_points_distance` | 0.3 | 控制点间距，越大轨迹越平滑 |

---

## 七、常见问题排查

### Go2 不响应 /cmd_vel
1. 检查 Go2 是否处于高层控制模式
2. 检查 Go2 自带避障是否已关闭
3. 运行 `rostopic echo /cmd_vel` 确认有数据输出
4. 检查 UDP 是否送达: `sudo tcpdump -i eth0 port 8082`

### 点云/Odometry 无数据
1. 确认 Fast-LIO 已启动且正常初始化
2. 检查 LiDAR 供电和数据线
3. 运行 `rostopic list` 确认话题名称

### Rviz 中看不到地图
1. 检查 TF 树: `rosrun rqt_tf_tree rqt_tf_tree`
2. 确认 `lidar_frame_id` 参数与 Fast-LIO 输出一致
3. 确认 static TF (base_link→lidar) 发布正常

### Go2 行走不稳定
1. 降低 `max_vel` 到 0.3 m/s
2. 降低 `max_acc` 到 0.2 m/s²
3. 检查地面是否过于光滑/不平整

---

## 八、与仿真模式对比

| 项目 | 仿真 (Gazebo) | 实机 (Go2) |
|------|---------------|------------|
| 启动命令 | `auto.sh` | `auto_real.sh` |
| launch 文件 | `run_in_sim.launch` | `run_on_real.launch` |
| odometry 话题 | `/Odometry_gazebo` | `/Odometry` |
| 点云话题 | `/livox/Pointcloud2` | `/cloud_registered` |
| 机器人控制 | `junior_ctrl` (RL) | `twist_sub` (HighCmd) |
| 速度上限 | 1.0 m/s | 0.4 m/s |
| 计算平台 | 本地 Gazebo 仿真 | 笔记本 (Fast-LIO+Planner) |
