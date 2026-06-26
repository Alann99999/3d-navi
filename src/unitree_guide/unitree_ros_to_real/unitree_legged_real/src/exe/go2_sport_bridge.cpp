/**********************************************************************
 Go2 Sport Bridge: ROS /cmd_vel → Go2 SportClient Move()
 All sleeps use std::chrono to avoid ROS clock issues.
***********************************************************************/
#include <ros/ros.h>
#include <geometry_msgs/Twist.h>
#include <iostream>
#include <cmath>
#include <string>
#include <thread>
#include <chrono>

#include <unitree/robot/go2/sport/sport_client.hpp>
#include <unitree/robot/channel/channel_subscriber.hpp>
#include <unitree/idl/go2/SportModeState_.hpp>

#define TOPIC_HIGHSTATE "rt/sportmodestate"
using namespace std::chrono;

unitree_go::msg::dds_::SportModeState_ g_state;
unitree::robot::go2::SportClient *g_sc = nullptr;
double g_vx = 0, g_vy = 0, g_vyaw = 0;
int g_cmd_seq = 0;
auto g_last_cmd = steady_clock::now();

void stateHandler(const void *msg) {
  g_state = *(unitree_go::msg::dds_::SportModeState_ *)msg;
}

void cmdVelCallback(const geometry_msgs::Twist::ConstPtr &msg) {
  static int cb_cnt = 0;
  if (++cb_cnt % 10 == 1)
    std::cout << "[Bridge] CMD: vx=" << msg->linear.x << " vy=" << msg->linear.y << " wz=" << msg->angular.z << " #" << cb_cnt << std::endl;
  g_last_cmd = steady_clock::now();
  double vx = msg->linear.x, vy = msg->linear.y, vz = msg->angular.z;
  if (vx > 0.6) vx = 0.6; else if (vx < -0.6) vx = -0.6;
  if (vy > 0.6) vy = 0.6; else if (vy < -0.6) vy = -0.6;
  if (vz > 0.5) vz = 0.5; else if (vz < -0.5) vz = -0.5;

  if (fabs(vx) < 0.02 && fabs(vy) < 0.02 && fabs(vz) < 0.02) {
    g_vx = g_vy = g_vyaw = 0;
    if (g_sc) g_sc->StopMove();
  } else {
    g_vx = vx; g_vy = vy; g_vyaw = vz;
    if (g_sc) g_sc->Move(g_vx, g_vy, g_vyaw);
  }
  g_cmd_seq++;
}

int main(int argc, char **argv) {
  if (argc < 2) { fprintf(stderr, "Usage: %s <iface>\n", argv[0]); return 1; }
  std::string iface(argv[1]);

  // 1. DDS first (before ROS to avoid init conflicts)
  std::cout << "[Bridge] DDS init " << iface << "..." << std::endl;
  unitree::robot::ChannelFactory::Instance()->Init(0, iface);
  unitree::robot::go2::SportClient sc;
  g_sc = &sc;
  sc.SetTimeout(10.0f);
  sc.Init();
  unitree::robot::ChannelSubscriberPtr<unitree_go::msg::dds_::SportModeState_> suber;
  suber.reset(new unitree::robot::ChannelSubscriber<unitree_go::msg::dds_::SportModeState_>(TOPIC_HIGHSTATE));
  suber->InitChannel(stateHandler, 1);
  std::cout << "[Bridge] DDS OK" << std::endl;

  // 2. ROS init with AsyncSpinner
  ros::init(argc, argv, "go2_sport_bridge");
  ros::NodeHandle nh;
  ros::AsyncSpinner spinner(1);
  spinner.start();
  ros::Subscriber sub = nh.subscribe("/cmd_vel", 1, cmdVelCallback);
  std::cout << "[Bridge] ROS OK. Wait state..." << std::endl;

  // 3. Wait for state
  std::this_thread::sleep_for(milliseconds(1000));
  std::cout << "[Bridge] State: pos(" << g_state.position()[0]
            << "," << g_state.position()[1] << "," << g_state.position()[2]
            << ") yaw:" << g_state.imu_state().rpy()[2]
            << " mode:" << (int)g_state.mode() << std::endl;

  // 4. Go2 already standing. Skip slow init, go directly to READY.
  // Move() commands work without explicit StandUp/BalanceStand when robot is standing.
  std::cout << "[Bridge] Current mode=" << (int)g_state.mode() << " READY" << std::endl;

  // 5. Main loop @ 50Hz
  while (ros::ok()) {
    // Watchdog disabled for testing
    // (thread-safe version will be added after core function verified)

    // Status print @ 1Hz
    static int cnt = 0;
    if (++cnt >= 50) {
      cnt = 0;
      std::cout << "[Bridge] pos(" << g_state.position()[0] << "," << g_state.position()[1]
                << ") vel(" << g_state.velocity()[0] << "," << g_state.velocity()[1]
                << ") yaw:" << g_state.imu_state().rpy()[2]
                << " cmd#:" << g_cmd_seq << std::endl;
    }

    std::this_thread::sleep_for(milliseconds(20)); // 50Hz
  }

  sc.StopMove();
  return 0;
}
