# 使用指南

## 构建工作空间

1. 终端打开3d-navi文件夹
2. 进入root模式：
```bash
sudo-s
```

3. 设置nvcc环境：
```bash
export PATH=/usr/local/cuda/bin:$PATH
export CUDACXX=/usr/local/cuda/bin/nvcc
```

4. 验证库的完整性：
```bash
source /opt/ros/noetic/setup.bash
rospack find move_base_msgs

ls /usr/lib/x86_64-linux-gnu/liblcm.so
#或者
ls -lh ~/.local/lib | grep -E "liblcm\.so|liblcm\.a"

ldconfig -p | grep libmetis-gtsam  # 应当输出libmetis-gtsam.so => /usr/local/lib/libmetis-gtsam.so
```

5. 构建工作空间：
注：在构建过程中可能会出现一些报错没有列出，大部分是缺少环境，可以直接去问AI，但是重新构建的时候一定要删除掉原先构建的build文件和devel文件
```bash
sudo rm -rf build devel
```

```bash
#20系显卡
catkin_make -DCMAKE_CUDA_ARCHITECTURES=75
#30系显卡
catkin_make -DCMAKE_CUDA_ARCHITECTURES=80
#30系移动版
catkin_make -DCMAKE_CUDA_ARCHITECTURES=86
#40系显卡
catkin_make -DCMAKE_CUDA_ARCHITECTURES=89
```

注：以下所有的操作均是在 3d-navi 下进行

## 操作步骤

### 1. 启动RL控制器
终端打开 3d-navi，进入 root 模式，启动虚拟手柄:
```bash
sudo -s
source ./devel/setup.bash
rosrun unitree_guide virtual_joy.py
```
这里可能会报错 “ ModuleNotFoundError: No module named 'uinput' ”，解决方案如下：
```bash
#安装
sudo apt update
sudo apt install python3-uinput

#加载
sudo modprobe uinput

#测试
lsmod | grep uinput
```

另开终端，进入root,启动 Gazebo 仿真环境并运行控制器：
```bash
sudo -s
. auto.sh   # 等待 Unitree A1 机器人展开
./devel/lib/unitree_guide/junior_ctrl
```

在终端中：
按键 2：站立
按键 6：切换为 RL 模式（此时接收 cmd_vel 消息）
可使用 rqt_robot_steering 测试能否接收 cmd_vel 消息：
```bash
#另开终端执行
rosrun rqt_robot_steering rqt_robot_steering 
```
拖动rqt看 Gazebo 中的机器狗是否移动即可

### 2. 启动 ego-planner
```bash
#另开终端
source ./devel/setup.bash
roslaunch ego_planner run_in_sim.launch  # 局部导航模块

#另开终端
source ./devel/setup.bash
roslaunch ego_planner rviz.launch  # RVIZ 可视化
```

### 3. 启动 PCT-planner (注意与前面构建的python版本要相同)
```bash
# 另开终端进入PCT-planner，将分层地图可视化在RVIZ中
cd tomography/scripts/ 
python3 tomography.py --scene Building

# 另开终端进入PCT-planner，启用 interactive_marker_server
cd planner/scripts/
export LD_LIBRARY_PATH=$LD_LIBRARY_PATH:home/YOUR-NAME/3d-navi/PCT_planner/planner/lib/3rdparty/gtsam-4.1.1/install/lib
python3 plan.py --scene Building
```

## 实机部署说明

需针对 ego-planner 的 run_in_sim.launch 配置文件，完成以下关键参数调整：

1.里程计话题配置：将 odom_topic 修改为真实激光雷达的里程计输出话题，例如使用 fast-lio 时，需配置为 /Odometry；

2.点云话题配置：将 cloud_topic 修改为真实激光雷达的点云输出话题，例如使用 fast-lio 时，需配置为 /cloud_registered；

3.flight_type配置：根据实际需求，调整 flight_type 参数以匹配目标运行模式。

Go2 设备配置要求

1.工作模式配置：需参照 go2_sdk 文档，将设备切换至 move_base 模式，确保其可正常接收 cmd_vel 控制指令，并关闭设备自带的避障功能；

2.激光雷达安装规范：激光雷达的装配位置会直接影响，里程计的定位精度和ego-planner的grid—map，部署时需严格遵循倾斜安装的相关技术要求。

PCT-planner 组件说明
PCT-planner 为独立功能组件，运行时不会与其他系统组件产生冲突。其工作流程为：PCT-planner 完成路径规划后，ego-planner 将自动接收规划结果并发布 cmd_vel 控制指令。

