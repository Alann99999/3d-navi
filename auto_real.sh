#!/bin/bash
# ============================================================
#  Go2 实机 3D 导航一键启动脚本
#  替代 auto.sh (仿真模式)，用于真实 Go2 机器狗导航部署
#
#  网络拓扑:
#    笔记本 eno1 (有线网口)
#      ├── 主 IP:   192.168.1.50/24    ← 接收雷达点云数据
#      └── 辅助 IP: 192.168.123.162/24 ← 与 Go2 通信
#    Livox Mid-360 雷达:  192.168.1.121 → 192.168.1.50
#    Go2 高层控制:        192.168.123.161:8082
# ============================================================
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# ================================================================
# 网络配置 (根据实际情况修改)
# ================================================================
# -- Go2 控制 --
ROBOT_IP="192.168.123.161"       # Go2 高层控制 IP
ROBOT_PORT="8082"                 # Go2 高层控制端口
ROBOT_SUBNET="192.168.123"       # Go2 所在网段

# -- 雷达 --
LIDAR_IP="192.168.1.121"         # Livox Mid-360 自身 IP
LIDAR_HOST_IP="192.168.1.50"     # 笔记本接收雷达数据的 IP
LIDAR_SUBNET="192.168.1"         # 雷达所在网段

# -- 笔记本网络接口 --
NET_IF="eno1"                     # 有线网口名称 (用 ip a 确认)
# ================================================================

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m'

ok_msg()  { echo -e "${GREEN}  ✓${NC} $1"; }
warn_msg(){ echo -e "${YELLOW}  ⚠${NC} $1"; }
err_msg() { echo -e "${RED}  ✗${NC} $1"; }

echo "============================================="
echo "  Go2 实机 3D 导航一键启动"
echo "============================================="
echo "  雷达 IP:     ${LIDAR_IP} → ${LIDAR_HOST_IP}"
echo "  机器人 IP:   ${ROBOT_IP}:${ROBOT_PORT}"
echo "  网络接口:    ${NET_IF}"
echo "============================================="
echo ""

# ---- Step 1: 检查 ROS 环境 ----
echo "[1/6] 检查 ROS 环境..."
if [ -z "${ROS_DISTRO:-}" ]; then
    echo "  正在 source ROS Noetic..."
    source /opt/ros/noetic/setup.bash
fi
if [ -f ./devel/setup.bash ]; then
    source ./devel/setup.bash
else
    err_msg "未找到 ./devel/setup.bash，请先 catkin_make 编译工作空间"
    exit 1
fi
ok_msg "ROS 环境就绪 (distro: $ROS_DISTRO)"

# ---- Step 2: 检查网络 ----
echo "[2/6] 检查网络配置..."

# 检查网口是否存在
if ! ip link show "$NET_IF" > /dev/null 2>&1; then
    err_msg "网络接口 ${NET_IF} 不存在! 请检查网线连接或在脚本顶部修改 NET_IF"
    echo "  可用接口:"
    ip -br link show | grep -v lo
    exit 1
fi
ok_msg "接口 ${NET_IF} 存在"

# 检查雷达网段 IP
if ip addr show "$NET_IF" | grep -q "${LIDAR_HOST_IP}"; then
    ok_msg "雷达网段 IP ${LIDAR_HOST_IP}/24 已配置"
else
    warn_msg "雷达网段 IP ${LIDAR_HOST_IP} 未在 ${NET_IF} 上配置"
    echo "    执行: sudo ip addr add ${LIDAR_HOST_IP}/24 dev ${NET_IF}"
fi

# 检查 Go2 网段 IP
if ip addr show "$NET_IF" | grep -q "${ROBOT_SUBNET}"; then
    ok_msg "Go2 网段 IP 已配置 (${ROBOT_SUBNET}.x/24)"
else
    warn_msg "Go2 网段 IP 未在 ${NET_IF} 上配置"
    echo "    执行: sudo ip addr add ${ROBOT_SUBNET}.162/24 dev ${NET_IF}"
fi

# 检查雷达连通性
echo "[3/6] 检查设备连通性..."
if ping -c 1 -W 2 "$LIDAR_IP" > /dev/null 2>&1; then
    ok_msg "雷达可达 (${LIDAR_IP})"
else
    warn_msg "雷达 (${LIDAR_IP}) ping 不通，可能禁 ping 但 UDP 数据可用"
fi

# 检查 Go2 连通性
if ping -c 1 -W 2 "$ROBOT_IP" > /dev/null 2>&1; then
    ok_msg "Go2 高层控制可达 (${ROBOT_IP})"
else
    warn_msg "Go2 (${ROBOT_IP}) ping 不通"
    echo "    如果 Go2 IP 不是 ${ROBOT_IP}，请修改脚本顶部的 ROBOT_IP"
    echo "    继续尝试启动 (UDP 可能仍可用)..."
fi

# ---- Step 4: 清理旧进程 ----
echo "[4/6] 清理旧进程..."
pkill -f "ros_udp" 2>/dev/null && ok_msg "已终止旧 ros_udp 进程" || true
pkill -f "twist_sub" 2>/dev/null && ok_msg "已终止旧 twist_sub 进程" || true
pkill -f "ego_planner" 2>/dev/null && ok_msg "已终止旧 ego_planner 进程" || true
pkill -f "traj_server" 2>/dev/null && ok_msg "已终止旧 traj_server 进程" || true
sleep 1
ok_msg "清理完成"

# ---- Step 5: 启动导航系统 ----
echo "[5/6] 启动导航栈..."
echo "  包含: ros_udp (UDP桥) + twist_sub (cmd_vel→Go2) + ego_planner + rviz"
echo ""

roslaunch unitree_legged_real real_navigation.launch &
LAUNCH_PID=$!
sleep 3

if ! ps -p "$LAUNCH_PID" > /dev/null 2>&1; then
    echo ""
    err_msg "导航栈启动失败! 请检查 roslaunch 输出。"
    exit 1
fi
ok_msg "导航栈已启动 (PID: $LAUNCH_PID)"

# ---- Step 6: 提示下一步操作 ----
echo ""
echo "╔══════════════════════════════════════════════╗"
echo "║  $(ok_msg "系统就绪!")                          ║"
echo "║                                              ║"
echo "║  下一步操作:                                  ║"
echo "║  1. 另开终端启动 Fast-LIO                     ║"
echo "║     确认 /Odometry 和 /cloud_registered 有数据║"
echo "║  2. 在 Rviz 中使用 '2D Nav Goal' 设定目标    ║"
echo "║  3. 观察 Go2 开始自主导航                     ║"
echo "║  4. 遥控器始终在手，随时可按急停              ║"
echo "║  5. 按 Ctrl+C 停止所有进程                   ║"
echo "╚══════════════════════════════════════════════╝"
echo ""

# 等待用户 Ctrl+C
trap "echo ''; echo '正在关闭导航系统...'; kill $LAUNCH_PID 2>/dev/null; echo '已停止'; exit 0" SIGINT SIGTERM
wait $LAUNCH_PID
