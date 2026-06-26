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

std::unique_ptr<Custom> custom;

ros::Subscriber sub_high;
ros::Subscriber sub_low;

ros::Publisher pub_high;
ros::Publisher pub_low;

long high_count = 0;
long low_count = 0;

void highCmdCallback(const unitree_legged_msgs::HighCmd::ConstPtr &msg)
{
    if (!custom) return;

    printf("highCmdCallback is running !\t%ld\n", ::high_count);

    custom->high_cmd = rosMsg2Cmd(msg);

    unitree_legged_msgs::HighState high_state_ros;
    high_state_ros = state2rosMsg(custom->high_state);
    pub_high.publish(high_state_ros);

    printf("highCmdCallback ending !\t%ld\n\n", ::high_count++);
}

void lowCmdCallback(const unitree_legged_msgs::LowCmd::ConstPtr &msg)
{
    if (!custom) return;

    printf("lowCmdCallback is running !\t%ld\n", low_count);

    custom->low_cmd = rosMsg2Cmd(msg);

    unitree_legged_msgs::LowState low_state_ros;
    low_state_ros = state2rosMsg(custom->low_state);
    pub_low.publish(low_state_ros);

    printf("lowCmdCallback ending!\t%ld\n\n", ::low_count++);
}

int main(int argc, char **argv)
{
    ros::init(argc, argv, "ros_udp");

    ros::NodeHandle nh("~");  // private namespace for params

    // ---- ROS parameters for Go2 IP configuration ----
    std::string robot_ip_high, robot_ip_low;
    int high_port, low_port;

    nh.param<std::string>("robot_ip_high", robot_ip_high, "192.168.123.161");
    nh.param<int>("robot_port_high", high_port, 8082);
    nh.param<std::string>("robot_ip_low",  robot_ip_low,  "192.168.123.10");
    nh.param<int>("robot_port_low",  low_port,  8007);

    // Construct the Custom object with configurable IPs
    custom.reset(new Custom(robot_ip_high, high_port,
                             robot_ip_low,  low_port));

    ros::NodeHandle nh_public;

    ROS_INFO("============================================");
    ROS_INFO("[ros_udp] Unitree UDP Bridge Starting...");
    ROS_INFO("[ros_udp] Robot High-Level: %s:%d", robot_ip_high.c_str(), high_port);
    ROS_INFO("[ros_udp] Robot Low-Level:  %s:%d", robot_ip_low.c_str(), low_port);
    ROS_INFO("============================================");

    if (strcasecmp(argv[1], "LOWLEVEL") == 0)
    {
        sub_low = nh_public.subscribe("low_cmd", 1, lowCmdCallback);
        pub_low = nh_public.advertise<unitree_legged_msgs::LowState>("low_state", 1);

        LoopFunc loop_udpSend("low_udp_send", 0.002, 3,
                              boost::bind(&Custom::lowUdpSend, custom.get()));
        LoopFunc loop_udpRecv("low_udp_recv", 0.002, 3,
                              boost::bind(&Custom::lowUdpRecv, custom.get()));

        loop_udpSend.start();
        loop_udpRecv.start();

        ros::spin();
    }
    else if (strcasecmp(argv[1], "HIGHLEVEL") == 0)
    {
        sub_high = nh_public.subscribe("high_cmd", 1, highCmdCallback);
        pub_high = nh_public.advertise<unitree_legged_msgs::HighState>("high_state", 1);

        LoopFunc loop_udpSend("high_udp_send", 0.002, 3,
                              boost::bind(&Custom::highUdpSend, custom.get()));
        LoopFunc loop_udpRecv("high_udp_recv", 0.002, 3,
                              boost::bind(&Custom::highUdpRecv, custom.get()));

        loop_udpSend.start();
        loop_udpRecv.start();

        ros::spin();
    }
    else
    {
        std::cout << "Control level name error! Can only be highlevel or lowlevel(not case sensitive)" << std::endl;
        exit(-1);
    }

    return 0;
}
