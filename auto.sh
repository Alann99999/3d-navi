#!/bin/bash
set -euo pipefail

SCRIPT_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "$SCRIPT_DIR"

export CUDA_HOME=/usr/local/cuda-12.6
export PATH=/usr/local/cuda-12.6/bin:$PATH
export LD_LIBRARY_PATH=/usr/local/cuda-12.6/lib64:/usr/local/cuda-12.6/extras/CUPTI/lib64:/usr/lib/x86_64-linux-gnu/libcusparseLt/12:/usr/lib/x86_64-linux-gnu/nvshmem/12:/home/ruth/libtorch/lib:${LD_LIBRARY_PATH:-}

source /opt/ros/noetic/setup.bash
source ./devel/setup.bash

echo "Terminating gazebo and junior_ctrl processes..."
# 查找并关闭 gazebo 相关进程（避免误伤当前 shell）
status_gazebo=0
pkill -f 'roslaunch.*gazeboSim.launch' >/dev/null 2>&1 || status_gazebo=$?
pkill -x gazebo >/dev/null 2>&1 || true
pkill -x gzserver >/dev/null 2>&1 || true
pkill -x gzclient >/dev/null 2>&1 || true
pkill -f 'python3.*roslaunch.*gazeboSim.launch' >/dev/null 2>&1 || true
if [ $status_gazebo -eq 0 ]; then
    echo "Successfully terminated gazebo processes."
else
    echo "No gazebo processes found or failed to terminate."
fi

# 查找并关闭 junior_ctrl 进程
status_ctrl=0
pkill -x junior_ctrl >/dev/null 2>&1 || status_ctrl=$?
if [ $status_ctrl -eq 0 ]; then
    echo "Successfully terminated junior_ctrl processes."
else
    echo "No junior_ctrl processes found or failed to terminate."
fi

# Step 2: 进入上级目录并运行 catkin build
echo "Navigating to the parent directory and running catkin build..."

if [ $? -ne 0 ]; then
    echo "Failed to navigate to the parent directory. Exiting."
    exit 1
fi

catkin_make -DCATKIN_WHITELIST_PACKAGES="unitree_guide"
if [ $? -ne 0 ]; then
    echo "catkin build failed. Please check for errors."
    exit 1
fi
echo "catkin build completed successfully."
# Step3: 启动 gazeboSim.launch 和 junior_ctrl
echo "Launching ROS nodes..."

# 启动 gazeboSim.launch
sleep 2s
mkdir -p "$HOME/.ros"
# 将地图模型添加到环境变量中（兼容 root / 非 root 环境）
UNITREE_GAZEBO_PATH=$(rospack find unitree_gazebo 2>/dev/null || true)
if [ -z "$UNITREE_GAZEBO_PATH" ]; then
    echo "Error: cannot find package 'unitree_gazebo'. Please source ROS environment first."
    exit 1
fi
export GAZEBO_MODEL_PATH="${GAZEBO_MODEL_PATH:+$GAZEBO_MODEL_PATH:}$UNITREE_GAZEBO_PATH/models"
LOG_FILE="${HOME}/.ros/unitree_gazebo_sim.log"
: > "$LOG_FILE"
chmod 666 "$LOG_FILE" 2>/dev/null || true
nohup roslaunch unitree_guide gazeboSim.launch user_debug:=False rname:=a1 >"$LOG_FILE" 2>&1 &
LAUNCH_PID=$!
sleep 2
if ps -p "$LAUNCH_PID" > /dev/null 2>&1; then
    echo "Successfully launched gazeboSim.launch (PID: $LAUNCH_PID)."
    echo "Launch log: $LOG_FILE"
else
    echo "Failed to launch gazeboSim.launch. Exiting."
    cat "$LOG_FILE" 2>/dev/null || true
    exit 1
fi

#Step 4:打开雷达工作空间，并打开雷达fast-lio节点
# sleep 2s
# cd /home/cjh/livox_ws
# source ./devel/setup.bash
# roslaunch fast_lio mapping_mid360.launch&
# LAUNCH_PID=$!
# if [ $? -eq 0 ]; then
#     echo "Successfully launched mapping_mid360.launch (PID: $LAUNCH_PID)."
# else
#     echo "Failed to launch mapping_mid360.launch. Exiting."
#     exit 1
# fi

# Step 5: 返回到 unitree_guide 目录
# sleep 5s
# cd ~/unitree_ws
# # 启动 junior_ctrl
# ./devel/lib/unitree_guide/junior_ctrl
# CTRL_PID=$!
# if [ $? -eq 0 ]; then
#    echo "Successfully launched junior_ctrl (PID: $CTRL_PID)."
# else
#    echo "Failed to launch junior_ctrl. Exiting."
#    exit 1
# fi

#echo "All processes launched successfully."
