#include <ros/ros.h>
#include <unitree_legged_msgs/HighCmd.h>
#include <unitree_legged_msgs/HighState.h>
#include <unitree_legged_msgs/LowCmd.h>
#include <unitree_legged_msgs/LowState.h>
#include "unitree_legged_sdk/unitree_legged_sdk.h"
#include "convert.h"
#include <chrono>
#include <pthread.h>
#include <geometry_msgs/Twist.h>
#include <memory>
#include <string>

using namespace UNITREE_LEGGED_SDK;

class Custom
{
public:
    UDP low_udp;
    UDP high_udp;

    HighCmd high_cmd = {0};
    HighState high_state = {0};

    LowCmd low_cmd = {0};
    LowState low_state = {0};

public:
    Custom(const std::string& robot_ip_high, int high_port,
           const std::string& robot_ip_low,  int low_port)
        :
        low_udp(LOWLEVEL, 8091, robot_ip_low.c_str(), low_port),
        high_udp(8090, robot_ip_high.c_str(), high_port, sizeof(HighCmd), sizeof(HighState))
    {
        high_udp.InitCmdData(high_cmd);
        low_udp.InitCmdData(low_cmd);
    }

    void highUdpSend()
    {
        high_udp.SetSend(high_cmd);
        high_udp.Send();
    }

    void lowUdpSend()
    {
        low_udp.SetSend(low_cmd);
        low_udp.Send();
    }

    void lowUdpRecv()
    {
        low_udp.Recv();
        low_udp.GetRecv(low_state);
    }

    void highUdpRecv()
    {
        high_udp.Recv();
        high_udp.GetRecv(high_state);
    }
};

// Global pointer -- allocated in main() after reading ROS params
std::unique_ptr<Custom> custom;

ros::Subscriber sub_cmd_vel;
ros::Publisher pub_high;

long cmd_vel_count = 0;
ros::Time last_cmd_time;
const double WATCHDOG_TIMEOUT = 0.5;  // 500ms timeout

void cmdVelCallback(const geometry_msgs::Twist::ConstPtr &msg)
{
    if (!custom) return;
    last_cmd_time = ros::Time::now();

    custom->high_cmd = rosMsg2Cmd(msg);

    if (cmd_vel_count % 50 == 0)
    {
        ROS_INFO("[twist_sub] cmd_vel #%ld: vx=%.3f vy=%.3f wz=%.3f | mode=%d gait=%d",
                 cmd_vel_count,
                 custom->high_cmd.velocity[0],
                 custom->high_cmd.velocity[1],
                 custom->high_cmd.yawSpeed,
                 custom->high_cmd.mode,
                 custom->high_cmd.gaitType);
    }

    unitree_legged_msgs::HighState high_state_ros;
    high_state_ros = state2rosMsg(custom->high_state);
    pub_high.publish(high_state_ros);

    cmd_vel_count++;
}

void watchdogCallback(const ros::TimerEvent &)
{
    if (!custom) return;
    ros::Duration elapsed = ros::Time::now() - last_cmd_time;

    if (elapsed.toSec() > WATCHDOG_TIMEOUT)
    {
        if (custom->high_cmd.mode != 0)
        {
            ROS_WARN("[twist_sub] WATCHDOG: No /cmd_vel for %.2fs > %.2fs. "
                     "Forcing robot to idle stand.",
                     elapsed.toSec(), WATCHDOG_TIMEOUT);

            custom->high_cmd.mode = 0;
            custom->high_cmd.velocity[0] = 0.0f;
            custom->high_cmd.velocity[1] = 0.0f;
            custom->high_cmd.yawSpeed = 0.0f;
        }
    }
}

int main(int argc, char **argv)
{
    ros::init(argc, argv, "twist_sub");

    ros::NodeHandle nh("~");  // private namespace for params

    // ---- ROS parameters for Go2 IP configuration ----
    std::string robot_ip_high, robot_ip_low;
    int high_port, low_port;

    nh.param<std::string>("robot_ip_high", robot_ip_high, "192.168.123.161");
    nh.param<int>("robot_port_high", high_port, 8082);
    nh.param<std::string>("robot_ip_low",  robot_ip_low,  "192.168.123.10");
    nh.param<int>("robot_port_low",  low_port,  8007);

    last_cmd_time = ros::Time::now();

    // Construct the Custom object with configurable IPs
    custom.reset(new Custom(robot_ip_high, high_port,
                             robot_ip_low,  low_port));

    ros::NodeHandle nh_public;

    ROS_INFO("============================================");
    ROS_INFO("[twist_sub] Go2 Navigation Bridge Starting...");
    ROS_INFO("[twist_sub] Robot High-Level: %s:%d", robot_ip_high.c_str(), high_port);
    ROS_INFO("[twist_sub] Robot Low-Level:  %s:%d", robot_ip_low.c_str(), low_port);
    ROS_INFO("[twist_sub] Subscribing to:  /cmd_vel (geometry_msgs/Twist)");
    ROS_INFO("[twist_sub] Watchdog timeout: %.1f seconds", WATCHDOG_TIMEOUT);
    ROS_INFO("[twist_sub] Max vel linear:   0.6 m/s");
    ROS_INFO("[twist_sub] Max vel angular:  0.5 rad/s");
    ROS_INFO("============================================");

    pub_high = nh_public.advertise<unitree_legged_msgs::HighState>("high_state", 1);

    sub_cmd_vel = nh_public.subscribe("cmd_vel", 1, cmdVelCallback);

    ros::Timer watchdog_timer = nh_public.createTimer(ros::Duration(0.1), watchdogCallback);

    LoopFunc loop_udpSend("high_udp_send", 0.002, 3,
                          boost::bind(&Custom::highUdpSend, custom.get()));
    LoopFunc loop_udpRecv("high_udp_recv", 0.002, 3,
                          boost::bind(&Custom::highUdpRecv, custom.get()));

    loop_udpSend.start();
    loop_udpRecv.start();

    ros::spin();

    return 0;
}
